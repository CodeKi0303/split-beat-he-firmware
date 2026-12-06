#include "keyboard.h"
#include "adc_async.h"
#include "update_link.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static c77_engine engine;
static uint8_t response[64],response_pending,wire[64],incoming[64],local_status;
static unsigned local_writes,sends;
static bool satellite_fresh,relaying,queued;
static const uint8_t setting[]={0x00U,0x7dU,0,0,6U}; /* 32 kHz, six frames */
void c77_disable(c77_engine *e){e->output=0U;e->pressed_mask=0U;}
bool c77_source_fresh(const c77_engine *e,unsigned side,uint32_t now)
{(void)e;(void)now;return side==1U&&satellite_fresh;}
bool adc_scan_parse_tuning(const uint8_t p[5],uint32_t *hz,uint8_t *filter)
{*hz=32000U;*filter=p[4];return !memcmp(p,setting,5);}
bool adc_tuning_command(c77_engine *e,const uint8_t q[64],uint8_t r[64],uint32_t now,bool allow_write)
{
    (void)e;(void)now;
    assert(allow_write&&relaying&&q[3]==ADC_TUNING_COMMAND&&update_frame_valid(q));
    assert(!memcmp(q+8,setting,5));
    local_writes++;r[6]=local_status;return true;
}
static uint32_t running_hz=96000U;
static uint8_t running_filter=8U;
uint32_t adc_scan_rate(void){return running_hz;}
uint8_t adc_scan_filter(void){return running_filter;}
void split_update_mode(bool enable){relaying=enable;}
bool split_update_send(const uint8_t p[64])
{assert(relaying&&update_frame_valid(p));memcpy(wire,p,64);sends++;return true;}
bool split_update_read(uint8_t p[64])
{if(!queued)return false;memcpy(p,incoming,64);queued=false;return true;}

#include "../src/adc_pair.inc"

static void setup(void)
{
    memset(&engine,0,sizeof engine);memset(&adc_pair,0,sizeof adc_pair);
    response_pending=local_status=0U;local_writes=sends=0U;
    satellite_fresh=true;relaying=queued=false;
}
static void request_payload(uint8_t length)
{
    uint8_t q[64]={'C','7',1U,ADC_PAIR_COMMAND,42U,0,0,length};
    if(length)memcpy(q+8,setting,5);
    update_frame_finish(q);
    assert(adc_pair_request(q,1000U));
}
static void request(void){request_payload(5U);}
static void reply(uint8_t status,bool matching,uint32_t now)
{
    memcpy(incoming,wire,64);incoming[3]|=0x80U;
    incoming[6]=status;if(!matching)incoming[12]=4U;
    update_frame_finish(incoming);queued=true;adc_pair_poll(now);
}
int main(void)
{
    setup();satellite_fresh=false;request();
    assert(!relaying&&response_pending&&response[6]==C77_NOT_READY&&!local_writes&&!sends);
    setup();engine.output=1U;request();
    assert(!relaying&&response[6]==C77_BUSY&&!local_writes);
    setup();request();adc_pair_poll(1100U);
    assert(relaying&&!response_pending&&!local_writes&&sends==1U);
    reply(0U,true,1200U);
    assert(!relaying&&response_pending&&!response[6]&&response[7]==5U&&local_writes==1U&&!adc_pair.uncertain);
    setup();request();adc_pair_poll(1100U);reply(0U,false,1200U);
    assert(!relaying&&response[6]==C77_NOT_READY&&!local_writes&&adc_pair.uncertain);
    setup();request();adc_pair_poll(1100U);reply(C77_BAD_CONFIG,true,1200U);
    assert(!relaying&&response[6]==C77_BAD_CONFIG&&!local_writes);
    setup();request();adc_pair_poll(1100U);adc_pair_poll(501000U);
    assert(!relaying&&response[6]==C77_NOT_READY&&!local_writes&&adc_pair.uncertain);
    setup();request();adc_pair_poll(1100U);adc_pair_cancel();
    assert(!relaying&&!response_pending&&!local_writes&&adc_pair.uncertain);
    setup();request();adc_pair_poll(1100U);local_status=C77_NOT_READY;reply(0U,true,1200U);
    assert(!relaying&&response[6]==C77_NOT_READY&&local_writes==1U&&adc_pair.uncertain);
    setup();request_payload(0U);adc_pair_poll(1100U);
    assert(relaying&&wire[7]==0U);
    memcpy(incoming,wire,64);incoming[3]|=0x80U;incoming[7]=5U;memcpy(incoming+8,setting,5U);
    update_frame_finish(incoming);queued=true;adc_pair_poll(1200U);
    assert(!relaying&&!response[6]&&response[7]==5U&&!memcmp(response+8,setting,5U)&&!local_writes&&!adc_pair.uncertain);
    setup();request_payload(0U);adc_pair_poll(1100U);adc_pair_poll(501000U);
    assert(!relaying&&response[6]==C77_NOT_READY&&!local_writes&&!adc_pair.uncertain);
    setup();adc_pair_watch_link(1000U);
    engine.output=engine.restore_output_pending=1U;
    satellite_fresh=false;adc_pair_watch_link(1100U);
    /* 0.7.0: output that was on resumes after the automatic resync. */
    assert(adc_pair.uncertain&&!engine.output&&engine.restore_output_pending&&engine.right_adc_pending);
    satellite_fresh=true;adc_pair_watch_link(1200U);
    assert(adc_pair.uncertain);
    request();assert(response[6]==C77_BUSY&&!adc_pair.pending); /* output still due to resume */
    engine.restore_output_pending=false;                            /* host turned output off */
    request();adc_pair_poll(1300U);reply(0U,true,1400U);
    assert(!adc_pair.uncertain&&local_writes==1U);
    /* 0.7.0 automatic resync: the left's running tuning, no USB reply, no local write. */
    {
        static const uint8_t def[5]={0x00,0x77,0x01,0,8U},custom[5]={0x00,0x7d,0,0,6U}; /* 96 kHz/8, 32 kHz/6 */
        setup();adc_pair_init(def,def);
        assert(adc_pair.uncertain&&engine.right_adc_pending);
        satellite_fresh=false;adc_pair_watch_link(1000U);adc_pair_auto(1000U,true);
        assert(!adc_pair.pending&&!relaying);                      /* right half not there yet */
        satellite_fresh=true;adc_pair_watch_link(2000U);
        adc_pair_auto(2000U+ADC_PAIR_SETTLE_US-1U,true);assert(!adc_pair.pending); /* settling */
        adc_pair_auto(2000U+ADC_PAIR_SETTLE_US,false);assert(!adc_pair.pending);   /* USB request busy */
        engine.cal_state=1U;adc_pair_auto(2000U+ADC_PAIR_SETTLE_US,true);assert(!adc_pair.pending);engine.cal_state=0U;
        engine.restore_output_pending=true;
        adc_pair_auto(2000U+ADC_PAIR_SETTLE_US,true);
        assert(adc_pair.pending&&adc_pair.automatic&&relaying&&engine.restore_output_pending);
        adc_pair_watch_link(30000U);assert(engine.right_adc_pending);
        adc_pair_poll(30000U);
        assert(sends==1U&&wire[3]==ADC_PAIR_COMMAND&&wire[7]==5U&&!memcmp(wire+8,def,5U)&&(wire[4]|wire[5])&&update_frame_valid(wire));
        reply(0U,true,31000U);
        assert(!relaying&&!adc_pair.pending&&!adc_pair.uncertain&&!response_pending&&!local_writes&&!engine.dirty);
        adc_pair_watch_link(32000U);assert(!engine.right_adc_pending);
        /* Its own S7 pause is not a link loss, and a confirmed right half is not written again. */
        adc_pair_auto(2000000U,true);assert(!adc_pair.pending&&sends==1U);
        /* A failed automatic write retries after 1 s; a timeout counts as a failure too. */
        setup();adc_pair_init(def,def);satellite_fresh=true;adc_pair_watch_link(0U);
        adc_pair_auto(ADC_PAIR_SETTLE_US,true);adc_pair_poll(ADC_PAIR_SETTLE_US+100U);reply(C77_BAD_CONFIG,true,ADC_PAIR_SETTLE_US+200U);
        assert(adc_pair.uncertain&&!response_pending&&adc_pair.retry_at==ADC_PAIR_SETTLE_US+ADC_PAIR_RETRY_US);
        adc_pair_auto(ADC_PAIR_SETTLE_US+ADC_PAIR_RETRY_US-1U,true);assert(!adc_pair.pending);
        adc_pair_auto(ADC_PAIR_SETTLE_US+ADC_PAIR_RETRY_US,true);assert(adc_pair.pending&&adc_pair.automatic);
        adc_pair_poll(ADC_PAIR_SETTLE_US+ADC_PAIR_RETRY_US+10U);adc_pair_poll(ADC_PAIR_SETTLE_US+ADC_PAIR_RETRY_US+500000U);
        assert(!adc_pair.pending&&adc_pair.uncertain&&!response_pending&&
               adc_pair.retry_at==ADC_PAIR_SETTLE_US+2U*ADC_PAIR_RETRY_US);
        /* A mismatched echo is not a confirmation. */
        setup();adc_pair_init(def,def);satellite_fresh=true;adc_pair_watch_link(0U);
        adc_pair_auto(ADC_PAIR_SETTLE_US,true);adc_pair_poll(ADC_PAIR_SETTLE_US+1U);reply(0U,false,ADC_PAIR_SETTLE_US+2U);
        assert(adc_pair.uncertain);
        /* Link loss while output is off (set by the host) does not turn it back on. */
        setup();adc_pair_init(def,def);satellite_fresh=true;adc_pair_watch_link(0U);
        satellite_fresh=false;adc_pair_watch_link(10U);assert(!engine.restore_output_pending);
        /* No host request starts during a transaction. */
        setup();adc_pair_init(def,def);satellite_fresh=true;adc_pair_watch_link(0U);adc_pair_auto(ADC_PAIR_SETTLE_US,true);
        {uint8_t q[64]={'C','7',1U,ADC_PAIR_COMMAND,42U,0,0,0};update_frame_finish(q);assert(!adc_pair_request(q,ADC_PAIR_SETTLE_US+1U));}
        /* A host write that differs from the saved tuning marks the settings dirty. */
        setup();adc_pair_init(def,def);adc_pair.uncertain=false;request();adc_pair_poll(1100U);reply(0U,true,1200U);
        assert(!response[6]&&local_writes==1U&&engine.dirty);
        setup();adc_pair_init(def,custom);adc_pair.uncertain=false;request();adc_pair_poll(1100U);reply(0U,true,1200U);
        assert(!response[6]&&local_writes==1U&&!engine.dirty);
        /* SAVE stores the running tuning only when it is not the build default. */
        uint8_t out[5];running_hz=96000U;running_filter=8U;assert(adc_pair_save_tuning(out)==NULL);
        running_hz=32000U;running_filter=6U;assert(adc_pair_save_tuning(out)==out&&!memcmp(out,custom,5U));
        running_hz=96000U;running_filter=8U;
    }
    puts("ADC pair: automatic resync after boot/link loss, retry, saved-tuning dirty flag; confirmed satellite first, missing satellite/output gates, mismatched echo, timeout, cancellation and partial failure PASS");
    return 0;
}
