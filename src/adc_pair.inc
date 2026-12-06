/* App-only ADC setting transaction. Use one existing C7 relay exchange
 * while output is off. Leave normal S7 packet format and timing unchanged.
 *
 * 0.7.0: the left half is the reference. The right half starts on its build
 * defaults, so after boot and after every right-link loss the left sends its
 * own scan rate and moving average to the right by itself (automatic
 * transaction, no USB reply). Output that was on, or waiting to be restored
 * from the saved settings, resumes once the right half has confirmed. */
#define ADC_PAIR_SETTLE_US 20000U   /* right half fresh this long before the automatic write */
#define ADC_PAIR_RETRY_US 1000000U  /* wait before retrying a failed automatic write */
static struct {
    uint8_t query[64];
    uint8_t saved[C77_ADC_TUNING_BYTES],boot_default[C77_ADC_TUNING_BYTES];
    uint32_t started,retry_at;
    uint16_t auto_sequence;
    bool pending,sent,uncertain,right_was_fresh,automatic;
} adc_pair;

static void adc_pair_encode(uint8_t out[C77_ADC_TUNING_BYTES],uint32_t hz,uint8_t filter)
{
    out[0]=(uint8_t)hz;out[1]=(uint8_t)(hz>>8);out[2]=(uint8_t)(hz>>16);out[3]=(uint8_t)(hz>>24);out[4]=filter;
}
/* Boot. boot_default: the build's tuning before any saved one was applied;
 * saved: the tuning now running (saved and applied, or the default). The
 * right half is unconfirmed until the first automatic write succeeds. */
static void adc_pair_init(const uint8_t boot_default[C77_ADC_TUNING_BYTES],const uint8_t saved[C77_ADC_TUNING_BYTES])
{
    memset(&adc_pair,0,sizeof adc_pair);
    memcpy(adc_pair.boot_default,boot_default,C77_ADC_TUNING_BYTES);
    memcpy(adc_pair.saved,saved,C77_ADC_TUNING_BYTES);
    adc_pair.uncertain=true;
    engine.right_adc_pending=1U;
}
/* SAVE: NULL keeps the build default (settings format 81), otherwise the
 * running tuning is stored (format 82). */
static const uint8_t *adc_pair_save_tuning(uint8_t out[C77_ADC_TUNING_BYTES])
{
    adc_pair_encode(out,adc_scan_rate(),adc_scan_filter());
    return memcmp(out,adc_pair.boot_default,C77_ADC_TUNING_BYTES)?out:NULL;
}

static void adc_pair_watch_link(uint32_t now)
{
    engine.right_adc_pending=(uint8_t)(adc_pair.uncertain||adc_pair.pending);
    if(adc_pair.pending)return;
    bool fresh=c77_source_fresh(&engine,1,now);
    if(adc_pair.right_was_fresh&&!fresh){
        /* The right half may come back on its build defaults. */
        const bool resume=engine.output||engine.restore_output_pending;
        adc_pair.uncertain=true;
        c77_disable(&engine);
        engine.restore_output_pending=resume;
        engine.right_adc_pending=1U;
    }
    if(!adc_pair.right_was_fresh&&fresh&&(int32_t)(adc_pair.retry_at-(now+ADC_PAIR_SETTLE_US))<0)
        adc_pair.retry_at=now+ADC_PAIR_SETTLE_US;
    adc_pair.right_was_fresh=fresh;
}

static void adc_pair_result(uint8_t status,const uint8_t *values)
{
    if(adc_pair.automatic){
        if(status)adc_pair.retry_at=adc_pair.started+ADC_PAIR_RETRY_US;
        return;
    }
    memset(response,0,64);
    memcpy(response,adc_pair.query,6U);response[3]|=0x80U;
    response[6]=status;
    if(!status){response[7]=5U;memcpy(response+8,values,5U);}
    update_frame_finish(response);response_pending=1U;
}
static void adc_pair_end(void)
{
    adc_pair.pending=false;
    split_update_mode(false);
}
static bool adc_pair_request(const uint8_t q[64],uint32_t now)
{
    if(q[0]!='C'||q[1]!='7'||q[3]!=ADC_PAIR_COMMAND)return false;
    if(adc_pair.pending)return false; /* main reads no request during a transaction */
    adc_pair.automatic=false;
    memcpy(adc_pair.query,q,64U);
    uint32_t hz;
    uint8_t filter;
    if(!update_frame_valid(q)||q[6]||(q[7]!=0U&&q[7]!=5U))adc_pair_result(C77_BAD_PACKET,NULL);
    else if(q[7]&&!adc_scan_parse_tuning(q+8,&hz,&filter))adc_pair_result(C77_BAD_CONFIG,NULL);
    else if(engine.output||engine.restore_output_pending||engine.cal_state||engine.save_requested)
        adc_pair_result(C77_BUSY,NULL);
    else if(!c77_source_fresh(&engine,1,now))adc_pair_result(C77_NOT_READY,NULL);
    else{
        if(q[7])c77_disable(&engine);
        engine.seen[1]=engine.sample[1].valid=0U;
        adc_pair.right_was_fresh=false; /* Intentional S7 pause. */
        adc_pair.started=now;adc_pair.pending=true;adc_pair.sent=false;
        split_update_mode(true);
    }
    return true;
}
/* Main loop, while no USB request is being served: write the left's running
 * tuning to an unconfirmed right half. Output is already off then. */
static void adc_pair_auto(uint32_t now,bool idle)
{
    if(adc_pair.pending||!adc_pair.uncertain||!idle||engine.cal_state||engine.save_requested||
       !c77_source_fresh(&engine,1,now)||(int32_t)(now-adc_pair.retry_at)<0)return;
    uint8_t *q=adc_pair.query;
    memset(q,0,64U);
    if(!++adc_pair.auto_sequence)adc_pair.auto_sequence=1U;
    q[0]='C';q[1]='7';q[2]=1U;q[3]=ADC_PAIR_COMMAND;
    q[4]=(uint8_t)adc_pair.auto_sequence;q[5]=(uint8_t)(adc_pair.auto_sequence>>8);q[7]=5U;
    adc_pair_encode(q+8,adc_scan_rate(),adc_scan_filter());
    update_frame_finish(q);
    if(engine.output)engine.restore_output_pending=true;
    c77_disable(&engine);
    engine.seen[1]=engine.sample[1].valid=0U;
    adc_pair.right_was_fresh=false; /* Intentional S7 pause. */
    adc_pair.automatic=true;adc_pair.started=now;adc_pair.pending=true;adc_pair.sent=false;
    engine.right_adc_pending=1U;
    split_update_mode(true);
}
static void adc_pair_poll(uint32_t now)
{
    if(!adc_pair.pending)return;
    if((uint32_t)(now-adc_pair.started)>=500000U){
        adc_pair.uncertain|=adc_pair.sent&&adc_pair.query[7];
        adc_pair_end();adc_pair_result(C77_NOT_READY,NULL);return;
    }
    if(!adc_pair.sent){
        adc_pair.sent=split_update_send(adc_pair.query);
        return;
    }
    uint8_t reply[64];
    if(!split_update_read(reply)||!update_frame_valid(reply)||reply[3]!=(ADC_PAIR_COMMAND|0x80U)||
       reply[4]!=adc_pair.query[4]||reply[5]!=adc_pair.query[5])return;
    uint8_t status=reply[6];
    if(!adc_pair.query[7]){
        uint32_t hz;
        uint8_t filter;
        if(!status&&(reply[7]!=5U||!adc_scan_parse_tuning(reply+8,&hz,&filter)))status=C77_NOT_READY;
        adc_pair_end();adc_pair_result(status,reply+8);return;
    }
    if(!status){
        if(reply[7]!=5U||memcmp(reply+8,adc_pair.query+8,5U))status=C77_NOT_READY;
        else if(!adc_pair.automatic){
            /* An automatic write sends the left's running tuning: nothing to change here. */
            uint8_t local[64];
            memcpy(local,adc_pair.query,sizeof local);local[3]=ADC_TUNING_COMMAND;update_frame_finish(local);
            (void)adc_tuning_command(&engine,local,reply,now,true);
            status=reply[6];
            if(!status&&memcmp(adc_pair.query+8,adc_pair.saved,C77_ADC_TUNING_BYTES))engine.dirty=1U;
        }
    }
    adc_pair.uncertain=status!=0U;
    adc_pair_end();adc_pair_result(status,adc_pair.query+8);
}
static void adc_pair_cancel(void)
{
    if(!adc_pair.pending)return;
    adc_pair.uncertain|=adc_pair.sent&&adc_pair.query[7];
    adc_pair_end();
}
