#pragma once
#include "lighting_reference_pure.h"
#include "../fsd/stalk_tx_pure.h"
#include "../can/tesla_can_fields_pure.h"

#ifndef P4_LIGHTING_BODY_TX_SUPPORTED
#define P4_LIGHTING_BODY_TX_SUPPORTED() (true)
#endif

// Lighting & Rear Fog Pilot features on BODY (and CHASSIS brake/status RX).
struct LightingTemplate {
  bool valid=false, sent=false;
  uint32_t ms=0, sentMs=0;
  uint8_t data[8]={}, last[8]={}, counter=0, dlc=8;
};
struct LightingRuntime {
  uint32_t epoch=0;
  LightingTemplate stalk, body, vcCtrl, vcleftMux1;
  bool vcCtrlBodySeen=false;
  LightingAp1RunPure run={};
  LightingAp1PushPure train={};
  LightingDynHighPure dynamic={};
  LightingHs2Pure hs2={};
  LightingHsTriplePullPure hsGesture={};
  LightingHornFlashPure horn={};
  LightingBrakeSignalPure brake[2]={};
  bool brakeSeen[2]={}; uint32_t brakeMs[2]={};
  uint8_t prevPush=0, prevPull=0, beam5=0, beamD4=0, beam6=3;
  uint32_t carPushMs=0, beam5Ms=0, beam6Ms=0;
  bool dynSent=false, horn3e9Sent=false;
  bool strobeReleaseNeeded=false, lastStrobePullSent=false;
  bool lastHornPullSent=false;
  uint8_t rearFogBurstEdges=0;
  bool rearFogBurstLevel=false, rearFogAsserted=false, rearFogContinuousActive=false;
  bool rearFogLampOn=false;
  uint32_t rearFogLampMs=0, lastRearFogEdgeMs=0, lastRearFogAttempt=0;
  uint32_t rearFogRevHoldUntilMs=0, rearFogLastUiZeroMs=0;
  bool rearFogWeAsserted=false, rearFogLevelHold=false, rearFogUiZeroPending=false;
  uint8_t rearFogHoldOffLeft=0, rearFogTurnOffTries=0;
  // Follow-frame single-shot: set when a fresh, non-echo stock 0x273 arrives from
  // BODY. The main tick consumes it once and mirrors the frame with one bit
  // changed, instead of re-sending a stale template on a free-running timer.
  bool rearFogFollowPending=false;
  uint32_t rearFogFollowMs=0;
  LightingExtGesturePure ext={};
  LightingCorneringPure cornering={};
  bool extBody3e9Sent=false, extStalk249Sent=false, vcleft3c2Sent=false, lastExtPullSent=false, lastBodyStrobePullSent=false, lastVcleftPullSent=false;
  bool corneringFollowPending=false, corneringAsserted=false;
  bool frontFogStrobeAsserted=false, frontFogStrobeSent=false;
  uint32_t lastBodyAttempt=0, lastStalkAttempt=0, lastVcleftAttempt=0, strobeConflicts=0;
  uint8_t stalkEchoRing[6][4]={};
  uint32_t stalkEchoMs[6]={};
  uint8_t stalkEchoHead=0;
  // ── SCCM 计数器分类 / 回环判定（amen.17，借自 t2can PR #47）──────────
  uint8_t stalkSccmCounter=0;        // 最近一次确认来自车端的 0x249 计数器
  bool stalkSccmCounterValid=false;
  bool lastStalkSentIdle=false;      // 我方最后一帧 0x249 是否不带指令
  uint32_t stalkAccepted=0;          // 通过过滤的 0x249 帧数（车端 + 无害待机帧）
  uint32_t stalkEchoDropped=0;       // 被判为回环丢弃的 0x249 帧数
  uint32_t stalkStaleSkips=0;        // 爆闪因模板过期暂停发送的 tick 数
  // ── 行车自动化扩展（AP 自动雨刮抑制 / 急刹双闪 / 倒车关后视镜防眩目）──
  LightingEmergHazardPure emergHazard={};
  bool emergHazardSent=false;
  bool apWiperActive=false;
  bool apWiper273FollowPending=false;
  uint32_t apWiperTxCount=0;
  bool solarValid=false, solarSent=false, solarFollowPending=false, reverseNoDimActive=false;
  uint8_t solarBus=P4_CHASSIS;
  uint8_t solarData[8]={}, solarLast[8]={};
  uint32_t solarMs=0, solarSentMs=0, lastSolarAttempt=0, reverseNoDimTxOk=0;
};
static portMUX_TYPE lightingSettingsMux=portMUX_INITIALIZER_UNLOCKED;
static LightingRuntime lightingState;
static bool lightingPermission=false;
static uint8_t lightingBrakeMode=0;
static bool lightingStrobeGesture=false;
static uint16_t lightingHsStepMs=(uint16_t)LIGHTING_HS_STEP_DEFAULT_MS; // 相邻拉/按最大间隔，网页可设
static uint8_t lightingPilotMode=0; // 0=off, 1=20x burst/gesture, 2=1Hz pilot pulse, 3=steady pilot
static bool lightingReverseRearFog=false;
static bool lightingHornFlash=false;
static bool lightingStalklessGesture=false;
static uint8_t lightingDoubleFlashCount=0; // 0=off, 2/3/5/7
static bool lightingLowBeamFollowStrobe=false;
static bool lightingFrontFogFollowStrobe=false;
static bool lightingCorneringFog=false;
static bool lightingFrontFogManual=false;
static uint8_t lightingApWiperOffMode=0; // 0=off, 1=0x3E9 DAS only, 2=0x3E9 + 0x273 AUTO->OFF
static uint8_t lightingEmergHazardKph=0; // 0=off, 40/50/60 km/h
static bool lightingReverseNoDim=false;  // 倒车时 0x2D3 UI_solarData 临时报白天关闭外后视镜防眩目
static uint32_t lightingTxOk=0,lightingTxFail=0;

static bool lightingApSnapshot(uint32_t now) {
  portENTER_CRITICAL(&stateMux);
  const bool ap=gateAPActive, valid=dasAutopilotStateValid;
  const uint8_t state=dasAutopilotState4;
  const uint32_t ms=lastDASStatusMillis;
  portEXIT_CRITICAL(&stateMux);
  // No reference harness exception: missing DAS data always closes the gate.
  return valid && ms!=0u && lightingApGateActivePure(ap,valid,state,ms,now);
}
static void lightingSettingsLoad(){
  Preferences p;uint32_t raw=0, ext=0, ext2=0, hsStep=LIGHTING_HS_STEP_DEFAULT_MS;
  if(p.begin("features",true)){raw=p.getUInt("lighting",0);ext=p.getUInt("lighting_ext",0);ext2=p.getUInt("lighting_ext2",0);hsStep=p.getUInt("hsStepMs",LIGHTING_HS_STEP_DEFAULT_MS);p.end();}
  lightingHsStepMs=(uint16_t)lightingHsStepSanitizePure(hsStep);
  if((raw&~0x3FFu)==0u&&(raw&0x100u)&&((raw>>1)&3u)<=2u){
    lightingPermission=(raw&1u)!=0;
    lightingBrakeMode=(raw>>1)&3u;
    lightingStrobeGesture=(raw&0x08u)!=0;
    const uint8_t pm=(uint8_t)(((raw>>4)&3u)|((raw&0x200u)?4u:0u));
    lightingPilotMode=(pm<=4u)?pm:0u;
    lightingReverseRearFog=(raw&0x40u)!=0;
    lightingHornFlash=(raw&0x80u)!=0;
  }
  if((ext&0x80000000u)!=0u){
    lightingStalklessGesture=(ext&0x01u)!=0u;
    lightingDoubleFlashCount=lightingDoubleFlashSanitizePure((uint8_t)((ext>>1)&0x07u));
    lightingLowBeamFollowStrobe=(ext&0x10u)!=0u;
    lightingCorneringFog=(ext&0x20u)!=0u;
    lightingFrontFogFollowStrobe=(ext&0x40u)!=0u;
    lightingFrontFogManual=(ext&0x80u)!=0u;
  }
  if((ext2&0x80000000u)!=0u){
    lightingApWiperOffMode=lightingApWiperModeSanitizePure((uint8_t)(ext2&0x03u));
    lightingEmergHazardKph=lightingEmergHazardKphSanitizePure((uint8_t)((ext2>>8)&0xFFu));
    lightingReverseNoDim=(ext2&0x04u)!=0u;
  }
}
static bool lightingExt2SettingsSave(uint8_t apWiperOffMode,uint8_t emergHazardKph,bool reverseNoDim){
  apWiperOffMode=lightingApWiperModeSanitizePure(apWiperOffMode);
  emergHazardKph=lightingEmergHazardKphSanitizePure(emergHazardKph);
  if(!canTxBarrierMutex||xSemaphoreTake(canTxBarrierMutex,pdMS_TO_TICKS(100))!=pdTRUE)return false;
  Preferences p;bool saved=false;
  const uint32_t value=0x80000000u|(uint32_t)(apWiperOffMode&0x03u)|(reverseNoDim?0x04u:0u)|((uint32_t)emergHazardKph<<8);
  if(p.begin("features",false)){
    saved=p.putUInt("lighting_ext2",value)==sizeof(uint32_t)&&p.getUInt("lighting_ext2",0)==value;
    p.end();
  }
  if(saved){
    portENTER_CRITICAL(&lightingSettingsMux);
    if(emergHazardKph==0u)lightingEmergHazardResetPure(lightingState.emergHazard);
    if(!reverseNoDim)lightingState.reverseNoDimActive=false;
    if(apWiperOffMode==0u)lightingState.apWiperActive=false;
    lightingApWiperOffMode=apWiperOffMode;
    lightingEmergHazardKph=emergHazardKph;
    lightingReverseNoDim=reverseNoDim;
    portEXIT_CRITICAL(&lightingSettingsMux);
  }
  xSemaphoreGive(canTxBarrierMutex);return saved;
}
static bool lightingExtSettingsSave(bool stalklessGesture,uint8_t doubleFlashCount,bool lowBeamFollow,bool corneringFog,bool frontFogFollow=false,bool frontFogManual=false){
  doubleFlashCount=lightingDoubleFlashSanitizePure(doubleFlashCount);
  if(!canTxBarrierMutex||xSemaphoreTake(canTxBarrierMutex,pdMS_TO_TICKS(100))!=pdTRUE)return false;
  Preferences p;bool saved=false;
  const uint32_t value=0x80000000u|(stalklessGesture?0x01u:0u)|(uint32_t(doubleFlashCount)<<1)|(lowBeamFollow?0x10u:0u)|(corneringFog?0x20u:0u)|(frontFogFollow?0x40u:0u)|(frontFogManual?0x80u:0u);
  if(p.begin("features",false)){
    saved=p.putUInt("lighting_ext",value)==sizeof(uint32_t)&&p.getUInt("lighting_ext",0)==value;
    p.end();
  }
  if(saved){
    portENTER_CRITICAL(&lightingSettingsMux);
    if(!stalklessGesture&&doubleFlashCount==0u){lightingExtGestureResetPure(lightingState.ext);lightingState.ext.releaseNeeded=true;}
    if(!corneringFog&&lightingCorneringFog&&!frontFogManual){lightingCorneringResetPure(lightingState.cornering);}
    lightingStalklessGesture=stalklessGesture;
    lightingDoubleFlashCount=doubleFlashCount;
    lightingLowBeamFollowStrobe=lowBeamFollow;
    lightingCorneringFog=corneringFog;
    lightingFrontFogFollowStrobe=frontFogFollow;
    lightingFrontFogManual=frontFogManual;
    portEXIT_CRITICAL(&lightingSettingsMux);
  }
  xSemaphoreGive(canTxBarrierMutex);return saved;
}
static bool lightingHsStepSave(uint32_t ms){
  ms=lightingHsStepSanitizePure(ms);
  if(!canTxBarrierMutex||xSemaphoreTake(canTxBarrierMutex,pdMS_TO_TICKS(100))!=pdTRUE)return false;
  Preferences p;bool saved=false;
  if(p.begin("features",false)){
    saved=p.putUInt("hsStepMs",ms)==sizeof(uint32_t)&&p.getUInt("hsStepMs",0)==ms;
    p.end();
  }
  if(saved){
    portENTER_CRITICAL(&lightingSettingsMux);
    if(ms!=lightingHsStepMs)lightingHsTriplePullResetPure(lightingState.hsGesture);
    lightingHsStepMs=(uint16_t)ms;
    portEXIT_CRITICAL(&lightingSettingsMux);
  }
  xSemaphoreGive(canTxBarrierMutex);return saved;
}
static bool lightingSettingsSaveAll(bool permission,uint8_t brakeMode,bool strobeGesture,uint8_t pilotMode,bool reverseRearFog,bool hornFlash){
  if(brakeMode>2u||pilotMode>4u||!canTxBarrierMutex||xSemaphoreTake(canTxBarrierMutex,pdMS_TO_TICKS(100))!=pdTRUE)return false;
  Preferences p;bool saved=false;
  if(p.begin("features",false)){
    const uint32_t value=0x100u|(permission?1u:0u)|(uint32_t(brakeMode)<<1)|(strobeGesture?0x08u:0u)|(uint32_t(pilotMode&3u)<<4)|((pilotMode&4u)?0x200u:0u)|(reverseRearFog?0x40u:0u)|(hornFlash?0x80u:0u);
    saved=p.putUInt("lighting",value)==sizeof(uint32_t)&&p.getUInt("lighting",0)==value;
    p.end();
  }
  if(saved){
    portENTER_CRITICAL(&lightingSettingsMux);
    if(permission!=lightingPermission||!permission){lightingState.run={};lightingState.train={};}
    if(brakeMode!=lightingBrakeMode)lightingDynHighResetPure(lightingState.dynamic);
    if(!strobeGesture&&lightingStrobeGesture)lightingHsTriplePullResetPure(lightingState.hsGesture);
    if(pilotMode!=lightingPilotMode){
      if(pilotMode!=1u){lightingState.rearFogBurstEdges=0;lightingState.rearFogBurstLevel=false;}
      if(pilotMode!=4u){lightingState.rearFogContinuousActive=false;}
    }
    if(!hornFlash&&lightingHornFlash){
      if(lightingState.horn.active&&lightingState.horn.pull)lightingState.horn.releaseNeeded=true;
      lightingState.horn.active=false;lightingState.horn.pull=false;lightingState.horn.burstEdgesLeft=0u;
    }
    lightingPermission=permission;
    lightingBrakeMode=brakeMode;
    lightingStrobeGesture=strobeGesture;
    lightingPilotMode=pilotMode;
    lightingReverseRearFog=reverseRearFog;
    lightingHornFlash=hornFlash;
    portEXIT_CRITICAL(&lightingSettingsMux);
  }
  xSemaphoreGive(canTxBarrierMutex);return saved;
}
static bool lightingSettingsSaveFull(bool permission,uint8_t brakeMode,bool strobeGesture,uint8_t pilotMode,bool reverseRearFog){
  portENTER_CRITICAL(&lightingSettingsMux);
  const bool hornFlash=lightingHornFlash;
  portEXIT_CRITICAL(&lightingSettingsMux);
  return lightingSettingsSaveAll(permission,brakeMode,strobeGesture,pilotMode,reverseRearFog,hornFlash);
}
static bool lightingSettingsSaveEx(bool permission,uint8_t brakeMode,bool strobeGesture,uint8_t pilotMode){
  portENTER_CRITICAL(&lightingSettingsMux);
  const bool revFog=lightingReverseRearFog;
  portEXIT_CRITICAL(&lightingSettingsMux);
  return lightingSettingsSaveFull(permission,brakeMode,strobeGesture,pilotMode,revFog);
}
static bool lightingSettingsSave(bool permission,uint8_t brakeMode){
  portENTER_CRITICAL(&lightingSettingsMux);
  const bool strobeGesture=lightingStrobeGesture;
  const uint8_t pilotMode=lightingPilotMode;
  portEXIT_CRITICAL(&lightingSettingsMux);
  return lightingSettingsSaveEx(permission,brakeMode,strobeGesture,pilotMode);
}
static bool lightingSetStrobeActive(bool active){
  if(!P4_LIGHTING_BODY_TX_SUPPORTED())return false;
  const uint32_t now=millis();
  portENTER_CRITICAL(&lightingSettingsMux);
  if(active){
    lightingHs2ArmPure(lightingState.hs2,now);
    lightingState.strobeReleaseNeeded=false;
  }else{
    if(lightingState.hs2.armed&&lightingState.hs2.pull)lightingState.strobeReleaseNeeded=true;
    lightingHs2DisarmPure(lightingState.hs2);
  }
  portEXIT_CRITICAL(&lightingSettingsMux);
  return true;
}
static bool lightingTriggerRearFogBurst(){
  if(!P4_LIGHTING_BODY_TX_SUPPORTED())return false;
  portENTER_CRITICAL(&lightingSettingsMux);
  if(lightingPilotMode==4u){
    lightingState.rearFogContinuousActive=!lightingState.rearFogContinuousActive;
    lightingState.rearFogBurstLevel=false;
    lightingState.lastRearFogEdgeMs=0u;
  }else{
    lightingState.rearFogBurstEdges=LIGHTING_REAR_FOG_FLASHES*2u;
    lightingState.rearFogBurstLevel=false;
    lightingState.lastRearFogEdgeMs=0u;
  }
  portEXIT_CRITICAL(&lightingSettingsMux);
  return true;
}
static void lightingObserve(uint8_t bus,uint32_t id,uint8_t dlc,const uint8_t *data,uint32_t epoch,uint32_t ms){
  if(!data||dlc>8u||id>0x7ffu||epoch==0u)return;
  const bool ap=lightingApSnapshot(ms);
  portENTER_CRITICAL(&lightingSettingsMux);
  if(lightingState.epoch!=epoch){lightingState=LightingRuntime{};lightingState.epoch=epoch;}
  auto &s=lightingState;
  if(bus==P4_CHASSIS&&((id==0x145u&&dlc==8u)||(id==0x39du&&dlc==5u))){
    const uint8_t i=id==0x145u?0u:1u;
    s.brake[i]=i==0?lightingDecodeBrake145Pure(data,dlc):lightingDecodeBrake39DPure(data,dlc);s.brakeMs[i]=ms;s.brakeSeen[i]=true;
  }
  if((bus==P4_BODY||bus==P4_CHASSIS)&&id==LIGHTING_ID_REAR_FOG_LAMP&&dlc>=2u){
    // 0x3E3 d1[1:0] VCRIGHT_rearFogLightStatus: 0=OFF, 1=ON, 2=FAULT, 3=SNA
    const bool nowOn=(data[LIGHTING_3E3_D1]&0x03u)==1u;
    if(s.rearFogLampMs!=0u&&s.rearFogLampOn&&!nowOn&&
       s.rearFogLastUiZeroMs!=0u&&lightingAgeOkPure(ms,s.rearFogLastUiZeroMs,600u)&&
       (!s.vcCtrl.sent||!lightingAgeOkPure(ms,s.vcCtrl.sentMs,250u))&&
       (lightingPilotMode==3u||s.rearFogRevHoldUntilMs!=0u)){
      // 收到原厂 0x273=0 后灯立即熄灭，说明本车型为电平保持型，切至持续保持
      s.rearFogLevelHold=true;
    }
    s.rearFogLampOn=nowOn;
    s.rearFogLampMs=ms?ms:1u;
  }
  if((bus==P4_BODY||bus==P4_CHASSIS)&&id==LIGHTING_ID_SOLAR_DATA&&dlc==8u){
    const bool echo=s.solarSent&&lightingAgeOkPure(ms,s.solarSentMs,250u)&&memcmp(data,s.solarLast,8)==0;
    if(!echo){
      // 优先以首次或当前实际出现 0x2D3 的总线为准；若 BODY 出现则优先记录 BODY
      if(!s.solarValid||bus==P4_BODY||s.solarBus==bus){
        s.solarValid=true;
        s.solarBus=bus;
        s.solarMs=ms?ms:1u;
        memcpy(s.solarData,data,8);
        s.solarFollowPending=true;
      }
    }
  }
  if(id==LIGHTING_ID_VEHICLE_CONTROL&&dlc>=3u&&dlc<=8u){
    const bool fromBody=(bus==P4_BODY);
    if(fromBody||(!s.vcCtrlBodySeen&&!s.vcCtrl.valid)){
      const bool echo=s.vcCtrl.sent&&lightingAgeOkPure(ms,s.vcCtrl.sentMs,119u)&&memcmp(data,s.vcCtrl.last,dlc)==0;
      if(!echo){
        s.vcCtrl.valid=true;
        s.vcCtrl.ms=ms;
        s.vcCtrl.dlc=dlc;
        if(fromBody)s.vcCtrlBodySeen=true;
        memset(s.vcCtrl.data,0,8);
        memcpy(s.vcCtrl.data,data,dlc);
        // Only the authoritative BODY copy arms the follow-frame shot. A CHASSIS
        // mirror must never re-arm it, otherwise the injector feeds itself.
        if(fromBody){
          s.rearFogFollowPending=true;
          s.rearFogFollowMs=ms?ms:1u;
          s.corneringFollowPending=true;
          s.apWiper273FollowPending=true;
        }
        if((data[LIGHTING_273_D0]&LIGHTING_273_FRONT_FOG_MASK)==0u){
          s.cornering.lastUiZeroMs=ms?ms:1u;
        }
        if((data[LIGHTING_273_D2]&LIGHTING_273_REAR_FOG_MASK)==0u){
          s.rearFogLastUiZeroMs=ms?ms:1u;
          if(s.rearFogLevelHold&&(lightingPilotMode==3u||s.rearFogRevHoldUntilMs!=0u)){
            s.rearFogUiZeroPending=true;
          }
        }
      }
    }
  }
  if(bus==P4_BODY){
    if(id==0x3f5u&&dlc>=6u){
      s.beam5=lightingHighBeamControlStatePure(data);s.beamD4=data[4];s.beam5Ms=ms;
      const bool frontFogOnNow=(data[5]&0x03u)==1u;
      if(s.cornering.lampMs!=0u&&s.cornering.lampOn&&!frontFogOnNow&&
         s.cornering.lastUiZeroMs!=0u&&lightingAgeOkPure(ms,s.cornering.lastUiZeroMs,600u)&&
         (!s.vcCtrl.sent||!lightingAgeOkPure(ms,s.vcCtrl.sentMs,250u))&&
         s.cornering.active){
        s.cornering.levelHold=true;
      }
      s.cornering.lampOn=frontFogOnNow;
      s.cornering.lampMs=ms?ms:1u;
    }
    if(id==0x3f6u&&dlc>=1u){s.beam6=lightingHighBeamLeftStatusPure(data);s.beam6Ms=ms;}
    if(id==LIGHTING_ID_VCLEFT_SWITCH&&dlc==8u){
      if(P4_LIGHTING_BODY_TX_SUPPORTED()){
        bool hornMux0=false;
        const bool hornPressed=lightingVcleftHornPressedPure(data,dlc,hornMux0);
        if(hornMux0){
          lightingHornFlashObservePure(s.horn,lightingHornFlash,hornPressed,true,ms);
        }
        bool hbMux1=false;
        const bool hbPressedRaw=lightingVcleftHighBeamBtnPure(data,dlc,hbMux1);
        const bool vcEcho=hbMux1&&s.vcleftMux1.sent&&lightingAgeOkPure(ms,s.vcleftMux1.sentMs,199u)&&
            memcmp(data,s.vcleftMux1.last,8)==0;
        if(hbMux1&&!vcEcho){
          s.vcleftMux1.valid=true;s.vcleftMux1.ms=ms;s.vcleftMux1.dlc=8;memcpy(s.vcleftMux1.data,data,8);
        }
        if(lightingPilotMode==1u){
          if(lightingRearFogGesturePure(data,true)){
            if(s.rearFogBurstEdges==0u){
              s.rearFogBurstEdges=LIGHTING_REAR_FOG_FLASHES*2u;
              s.rearFogBurstLevel=false;
              s.lastRearFogEdgeMs=0u;
            }
          }else if(lightingRearFogCancelGesturePure(data,true)){
            if(s.rearFogBurstEdges>0u){
              s.rearFogBurstEdges=0u;
              s.rearFogBurstLevel=false;
              s.lastRearFogEdgeMs=0u;
            }
          }
        }else if(lightingPilotMode==4u){
          if(lightingRearFogGesturePure(data,true)){
            if(!s.rearFogContinuousActive){
              s.rearFogContinuousActive=true;
              s.rearFogBurstLevel=false;
              s.lastRearFogEdgeMs=0u;
            }
          }else if(lightingRearFogCancelGesturePure(data,true)){
            if(s.rearFogContinuousActive){
              s.rearFogContinuousActive=false;
              s.rearFogBurstLevel=false;
              s.lastRearFogEdgeMs=0u;
            }
          }
        }
      }
    }
    if((id==0x249u&&dlc==4u)||(id==0x3e9u&&dlc==8u)){
      auto &t=id==0x249u?s.stalk:s.body;
      const bool stalk=id==0x249u;
      bool echo=false;
      bool carCounter=false;
      bool ringHit=false;
      uint8_t counter=0;
      if(stalk){
        counter=(uint8_t)(data[1]&15u);
        const bool idleDir=lighting249CarriesNoCommandPure(data);
        for(uint8_t ei=0;ei<6u;++ei){
          if(s.stalkEchoMs[ei]!=0u&&lightingAgeOkPure(ms,s.stalkEchoMs[ei],699u)&&memcmp(data,s.stalkEchoRing[ei],4)==0){
            ringHit=true;break;
          }
        }
        // 只有「待机方向」的车端帧参与计数器分类：爆闪族发送时永远避开车端
        // 后续 3 个计数（lighting249TxCounterPure），所以落在 +1/+2 上的待机帧
        // 必然是车端的。PULL/PUSH 帧不进这个通道，回环判定与原来完全一致，
        // AP 远光补推那串 PUSH（计数器连续 +1）因此不受影响。
        carCounter=lighting249IsCarCounterPure(counter,s.stalkSccmCounterValid,s.stalkSccmCounter)&&idleDir;
        if(!carCounter){
          // 我方最后一帧若是待机帧，它与车端待机帧逐字节同形且不携带任何指令：
          // 当成回环丢掉只会让模板过期（爆闪断流）并把 prevPull 卡在 PULL 上
          // （下一次拉拨杆不成上升沿，手势少计一次）。这种帧一律放行。
          const bool idleExempt=s.lastStalkSentIdle&&idleDir;
          if(!idleExempt&&ringHit)echo=true;
        }
        if(echo)s.stalkEchoDropped++;
      }else{
        echo=t.sent&&lightingAgeOkPure(ms,t.sentMs,199u)&&memcmp(data,t.last,6)==0;
      }
      const bool checksum=stalk?data[0]==leftStalkChecksumPure(data,data[1]&15u):data[7]==teslaAdditiveChecksumPure(0x3e9u,data);
      if(!echo&&checksum){
        t.valid=true;t.ms=ms;memcpy(t.data,data,dlc);
        if(stalk){
          s.stalkAccepted++;
          // 计数器基线只跟随「不是我方回环」的帧：首帧建立、车端跳计数时的
          // 自愈都靠这一条，否则基线一旦落后就再也认不出车端帧。
          if(!ringHit){s.stalkSccmCounter=counter;s.stalkSccmCounterValid=true;}
        }
        if(!stalk||(s.train.left==0&&!s.hs2.armed&&!s.strobeReleaseNeeded))t.counter=stalk?(data[1]&15u):(data[6]>>4);
        if(stalk){
          const uint8_t dir=(data[1]>>4)&3u;
          const bool quiet=!t.sent||!lightingAgeOkPure(ms,t.sentMs,LIGHTING_AP1_TX_QUIET_MS-1u);
          lightingAp1RunStepPure(s.run,lightingPermission&&ap&&activeTurnSignalVariant==TURN_SIGNAL_STALK,dir==2u&&s.prevPush!=2u,quiet,ms);
          s.prevPush=dir;if(dir==2u&&quiet)s.carPushMs=ms;
          if(P4_LIGHTING_BODY_TX_SUPPORTED()&&activeTurnSignalVariant==TURN_SIGNAL_STALK&&quiet){
            lightingExtGestureFeedPure(s.ext,lightingStalklessGesture,lightingDoubleFlashCount,dir==LIGHTING_249_HIGH_BEAM_PULL,ms);
          }
          if(P4_LIGHTING_BODY_TX_SUPPORTED()&&lightingStrobeGesture&&activeTurnSignalVariant==TURN_SIGNAL_STALK){
            const bool pullEdge=(dir==LIGHTING_249_HIGH_BEAM_PULL&&s.prevPull!=LIGHTING_249_HIGH_BEAM_PULL);
            const int8_t act=lightingHsGestureFeedPure(s.hsGesture,ms,pullEdge,s.hs2.armed,s.hs2.armedAtMs,lightingHsStepMs);
            if(act==LIGHTING_HS_ACTION_ARM){
              lightingHs2ArmAtPure(s.hs2,ms);
              s.strobeReleaseNeeded=false;
            }else if(act==LIGHTING_HS_ACTION_DISARM){
              if(s.hs2.pull)s.strobeReleaseNeeded=true;
              lightingHs2DisarmPure(s.hs2);
            }
          }
          s.prevPull=dir;
        }
      }
    }
  }
  portEXIT_CRITICAL(&lightingSettingsMux);
}
static void lightingService(){
  const uint32_t now=millis();
  if(!canTxBarrierMutex||xSemaphoreTake(canTxBarrierMutex,0)!=pdTRUE)return;
  const uint32_t epoch=canTxBarrierState.epoch;
  const bool bodyTxAllowed=P4_LIGHTING_BODY_TX_SUPPORTED();
  const bool transport=bodyTxAllowed&&!canTxAdministrativeHold&&!canUsbPassive()&&p4CanAllRunning()&&epoch!=0u&&(P4_BODY!=p4CanBusB()||twaiNonSummonAdmissionOpen());
  const bool ap=lightingApSnapshot(now);
  portENTER_CRITICAL(&stateMux);
  const uint8_t gear=gear118Raw;const uint32_t gearMs=gear118Ms;
  portEXIT_CRITICAL(&stateMux);
  portENTER_CRITICAL(&nagCtxMux);
  const bool speedValid=nagCtx.vehicleSpeedValid&&lightingAgeOkPure(now,nagCtx.lastVehicleSpeedMs,500u);
  const int32_t speed=nagPartySpeedKphX100Pure(nagCtx.vehicleSpeedRaw);
  portEXIT_CRITICAL(&nagCtxMux);
  portENTER_CRITICAL(&blinkAMux);
  const bool blinkerBusy=activeTurn!=STALK_IDLE||blinkerTxRequestState.pendingDir!=0u;
  portEXIT_CRITICAL(&blinkAMux);
  const FeifanBodySnapshot bodySnap=feifanBodySnapshot();
  CanFrame stalkOut={};stalkOut.bus=P4_BODY;bool sendStalk=false;
  enum StalkTxTarget:uint8_t{STALK_NONE=0,STALK_AP1,STALK_STROBE,STALK_STROBE_REL,STALK_HORN,STALK_HORN_REL,STALK_EXT,STALK_EXT_REL} stalkTarget=STALK_NONE;
  CanFrame bodyOut={};bodyOut.bus=P4_BODY;bool sendBody=false;
  CanFrame vcleftOut={};vcleftOut.bus=P4_BODY;bool sendVcleft=false;
  bool vcleftNextSent=false,vcleftNextPull=false;
  CanFrame fogOut={};fogOut.bus=P4_BODY;bool sendFog=false;
  CanFrame solarOut={};solarOut.bus=P4_CHASSIS;bool sendSolar=false;
  uint8_t stalkCounter=0,bodyCounter=0;
  bool requested=false,emergHazardOn=false,apWiperOffNow=false,wantRearFogOn=false,isBurstEdge=false,horn3e9Next=false,fogHoldOffStep=false;
  bool extBodyNext=false,wantFrontFogOn=false,touchFrontFog=false,cornerHoldOffStep=false;
  bool frontFogStrobeStep=false,frontFogStrobeRelease=false,touchWiper273=false;
  portENTER_CRITICAL(&lightingSettingsMux);
  auto &s=lightingState;
  if(s.epoch!=epoch){s=LightingRuntime{};s.epoch=epoch;}
  if(!transport){
    s.run={};s.train={};s.dynamic={};s.dynSent=false;s.horn3e9Sent=false;
    s.emergHazard.active=false;s.emergHazard.holdUntilMs=0u;s.emergHazardSent=false;
    s.apWiperActive=false;s.apWiper273FollowPending=false;
    s.reverseNoDimActive=false;s.solarFollowPending=false;
    s.extBody3e9Sent=false;s.extStalk249Sent=false;s.vcleft3c2Sent=false;s.lastVcleftPullSent=false;
    lightingHs2ResetPure(s.hs2);s.strobeReleaseNeeded=false;
    lightingHornFlashResetPure(s.horn);
    lightingExtGestureResetPure(s.ext);
    lightingCorneringResetPure(s.cornering);s.corneringFollowPending=false;s.corneringAsserted=false;
    s.frontFogStrobeAsserted=false;s.frontFogStrobeSent=false;
    s.rearFogBurstEdges=0u;s.rearFogBurstLevel=false;s.rearFogContinuousActive=false;s.rearFogAsserted=false;
    s.rearFogWeAsserted=false;s.rearFogRevHoldUntilMs=0u;s.rearFogUiZeroPending=false;
    s.rearFogHoldOffLeft=0u;s.rearFogTurnOffTries=0u;
  } else {
    lightingAp1RunStepPure(s.run,lightingPermission&&ap,false,true,now);
    lightingExtGestureStepPure(s.ext,lightingStalklessGesture,now);
    const bool beam=(lightingPermission&&ap&&s.run.running)||s.ext.latchedHighBeam;
    const bool hornPullLevel=lightingHornFlashStepPure(s.horn,lightingHornFlash,now);
    const bool hornActiveNow=s.horn.active;
    const bool isStalkCar=true;
    const bool extHoldStrobe=s.ext.holdStrobeActive;
    const bool extDoubleBurst=s.ext.doubleBurstEdgesLeft>0u;
    const bool ext249Active=isStalkCar&&(extHoldStrobe||extDoubleBurst);
    const bool hornOwns249=isStalkCar&&(hornActiveNow||s.horn.releaseNeeded);
    // 单周期仅推进一次 HS2 爆闪相位，确保 0x249 / 0x3E9 / 0x3C2 / 0x273 完全同相，避免交替闪烁
    const bool hs2Level=s.hs2.armed?lightingHs2LevelPure(s.hs2,now):false;
    LightingBrakeSignalPure a={},b={};
    if(s.brakeSeen[0]&&lightingAgeOkPure(now,s.brakeMs[0],300u))a=s.brake[0];
    if(s.brakeSeen[1]&&lightingAgeOkPure(now,s.brakeMs[1],300u))b=s.brake[1];
    const auto brake=lightingMergeBrakePure(a,b);
    const bool driveFresh=gearMs!=0u&&lightingAgeOkPure(now,gearMs,500u)&&speedValid;
    lightingDynHighStepPure(s.dynamic,driveFresh?lightingBrakeMode:0u,brake.brake,brake.hard,gear,driveFresh?speed:0);
    requested=s.dynamic.requested;
    emergHazardOn=lightingEmergHazardStepPure(s.emergHazard,driveFresh?lightingEmergHazardKph:0u,brake.brake,brake.hard,gear,driveFresh?speed:0,now);
    apWiperOffNow=(lightingApWiperOffMode!=LIGHTING_AP_WIPER_OFF)&&ap&&s.body.valid&&lightingAgeOkPure(now,s.body.ms,3000u)&&lighting3E9HasWiperDemandPure(s.body.data);
    s.apWiperActive=apWiperOffNow||(lightingApWiperOffMode==LIGHTING_AP_WIPER_DAS_AND_UI&&ap&&s.vcCtrl.valid&&lighting273IsWiperAutoPure(s.vcCtrl.data,s.vcCtrl.dlc));
    bool fresh=false,lit=false,cancel=false;
    lightingBeamReportPure(now,s.beam6Ms,s.beam6,s.beam5Ms,s.beam5,fresh,lit,cancel,s.beamD4,s.beam5Ms!=0u);
    LightingAp1TopupEventPure event={};
    bool train=false;
    if(!(beam&&isStalkCar))lightingAp1PushResetPure(s.train);
    else if(fresh||s.train.left!=0u)train=lightingAp1TopupDuePure(s.train,beam,fresh,lit,s.carPushMs!=0u&&lightingAgeOkPure(now,s.carPushMs,119u),s.carPushMs,now,LIGHTING_TOPUP_PROFILE_RETRY,&event);

    const bool stalkFresh=!blinkerBusy&&s.stalk.valid&&lightingAgeOkPure(now,s.stalk.ms,300u)&&(s.stalk.data[2]&15u)==0u;
    const bool stalkIdle=((s.stalk.data[1]>>4)&3u)==0u;
    const bool stalkReady=stalkFresh&&stalkIdle;
    const bool stalkReadyAp1=stalkFresh&&(stalkIdle||s.train.left>0u);
    const bool strobeActive=s.hs2.armed&&isStalkCar;
    // 模板过期时爆闪只是暂停发送（armed 保留，车端帧回来即续），这里只记账：
    // 面板上能区分「没发出去」和「我们把自己的帧过滤掉了」。
    if(strobeActive&&!stalkReady&&transport)s.stalkStaleSkips++;
    const bool strobeOwns=strobeActive||s.strobeReleaseNeeded||ext249Active||(isStalkCar&&s.ext.releaseNeeded);
    const uint8_t owner249=lighting249OwnerPure(strobeOwns,hornOwns249,train);
    if((strobeOwns||hornOwns249)&&train)s.strobeConflicts++;

    // A) 0x249 左拨杆通路（爆闪 / 扩展手势 / 喇叭闪灯 / AP 远光补推）
    if(owner249==LIGHTING_249_OWNER_STROBE&&stalkReady){
      if(strobeActive){
        const bool pullLevel=hs2Level;
        const bool flipped=(pullLevel!=s.lastStrobePullSent);
        if(flipped||uint32_t(now-s.lastStalkAttempt)>=20u){
          sendStalk=true;stalkTarget=STALK_STROBE;stalkOut.can_id=0x249u;stalkOut.can_dlc=4;memcpy(stalkOut.data,s.stalk.data,4);
          stalkCounter=lighting249TxCounterPure((uint8_t)((s.stalk.counter+1u)&15u),s.stalkSccmCounterValid,s.stalkSccmCounter);
          stalkOut.data[1]=(stalkOut.data[1]&0xc0u)|(pullLevel?LIGHTING_249_PULL_BIT:0x00u)|stalkCounter;
          stalkOut.data[0]=leftStalkChecksumPure(stalkOut.data,stalkCounter);
          s.lastStalkAttempt=now;s.lastStrobePullSent=pullLevel;
        }
      }else if(s.strobeReleaseNeeded){
        if(uint32_t(now-s.lastStalkAttempt)>=10u){
          sendStalk=true;stalkTarget=STALK_STROBE_REL;stalkOut.can_id=0x249u;stalkOut.can_dlc=4;memcpy(stalkOut.data,s.stalk.data,4);
          stalkCounter=lighting249TxCounterPure((uint8_t)((s.stalk.counter+1u)&15u),s.stalkSccmCounterValid,s.stalkSccmCounter);stalkOut.data[1]=(stalkOut.data[1]&0xc0u)|stalkCounter;
          stalkOut.data[0]=leftStalkChecksumPure(stalkOut.data,stalkCounter);s.lastStalkAttempt=now;
        }
      }else if(ext249Active){
        const bool pullLevel=extHoldStrobe?s.ext.holdStrobePull:s.ext.doubleBurstPull;
        const bool flipped=(pullLevel!=s.lastExtPullSent);
        if(flipped||uint32_t(now-s.lastStalkAttempt)>=20u){
          sendStalk=true;stalkTarget=STALK_EXT;stalkOut.can_id=0x249u;stalkOut.can_dlc=4;memcpy(stalkOut.data,s.stalk.data,4);
          stalkCounter=lighting249TxCounterPure((uint8_t)((s.stalk.counter+1u)&15u),s.stalkSccmCounterValid,s.stalkSccmCounter);
          stalkOut.data[1]=(stalkOut.data[1]&0xc0u)|(pullLevel?LIGHTING_249_PULL_BIT:0x00u)|stalkCounter;
          stalkOut.data[0]=leftStalkChecksumPure(stalkOut.data,stalkCounter);
          s.lastStalkAttempt=now;s.lastExtPullSent=pullLevel;s.extStalk249Sent=true;
        }
      }else if(s.ext.releaseNeeded){
        if(uint32_t(now-s.lastStalkAttempt)>=10u){
          sendStalk=true;stalkTarget=STALK_EXT_REL;stalkOut.can_id=0x249u;stalkOut.can_dlc=4;memcpy(stalkOut.data,s.stalk.data,4);
          stalkCounter=lighting249TxCounterPure((uint8_t)((s.stalk.counter+1u)&15u),s.stalkSccmCounterValid,s.stalkSccmCounter);stalkOut.data[1]=(stalkOut.data[1]&0xc0u)|stalkCounter;
          stalkOut.data[0]=leftStalkChecksumPure(stalkOut.data,stalkCounter);s.lastStalkAttempt=now;
        }
      }
    }else if(owner249==LIGHTING_249_OWNER_ALBERT&&isStalkCar&&!blinkerBusy&&s.stalk.valid&&((s.stalk.data[1]>>4)&3u)==0u&&(s.stalk.data[2]&15u)==0u){
      if(!hornActiveNow&&s.horn.releaseNeeded&&lightingAgeOkPure(now,s.stalk.ms,800u)){
        if(uint32_t(now-s.lastStalkAttempt)>=10u){
          sendStalk=true;stalkTarget=STALK_HORN_REL;stalkOut.can_id=0x249u;stalkOut.can_dlc=4;memcpy(stalkOut.data,s.stalk.data,4);
          stalkCounter=lighting249TxCounterPure((uint8_t)((s.stalk.counter+1u)&15u),s.stalkSccmCounterValid,s.stalkSccmCounter);stalkOut.data[1]=(stalkOut.data[1]&0xc0u)|stalkCounter;
          stalkOut.data[0]=leftStalkChecksumPure(stalkOut.data,stalkCounter);s.lastStalkAttempt=now;
        }
      }else if(hornActiveNow&&lightingAgeOkPure(now,s.stalk.ms,300u)){
        const bool flipped=(hornPullLevel!=s.lastHornPullSent);
        if(flipped||uint32_t(now-s.lastStalkAttempt)>=20u){
          sendStalk=true;stalkTarget=STALK_HORN;stalkOut.can_id=0x249u;stalkOut.can_dlc=4;memcpy(stalkOut.data,s.stalk.data,4);
          stalkCounter=lighting249TxCounterPure((uint8_t)((s.stalk.counter+1u)&15u),s.stalkSccmCounterValid,s.stalkSccmCounter);
          stalkOut.data[1]=(stalkOut.data[1]&0xc0u)|(hornPullLevel?LIGHTING_249_PULL_BIT:0x00u)|stalkCounter;
          stalkOut.data[0]=leftStalkChecksumPure(stalkOut.data,stalkCounter);
          s.lastStalkAttempt=now;s.lastHornPullSent=hornPullLevel;
        }
      }
    }else if(owner249==LIGHTING_249_OWNER_AP1&&stalkReadyAp1&&uint32_t(now-s.lastStalkAttempt)>=10u){
      sendStalk=true;stalkTarget=STALK_AP1;stalkOut.can_id=0x249u;stalkOut.can_dlc=4;memcpy(stalkOut.data,s.stalk.data,4);
      stalkCounter=(s.stalk.counter+1u)&15u;stalkOut.data[1]=(stalkOut.data[1]&0xc0u)|0x20u|stalkCounter;
      stalkOut.data[0]=leftStalkChecksumPure(stalkOut.data,stalkCounter);s.lastStalkAttempt=now;
    }

    // B) 0x3E9 车身通路（AP 远光 / 近光跟随爆闪 / 动态刹车灯 / 急刹自动双闪 / AP 自动雨刮抑制）
    bool bodyStrobeActive=false,bodyStrobeLevel=false;
    if(lightingLowBeamFollowStrobe){
      if(s.hs2.armed){bodyStrobeActive=true;bodyStrobeLevel=hs2Level;}
      else if(extHoldStrobe){bodyStrobeActive=true;bodyStrobeLevel=s.ext.holdStrobePull;}
      else if(extDoubleBurst){bodyStrobeActive=true;bodyStrobeLevel=s.ext.doubleBurstPull;}
      else if(hornActiveNow){bodyStrobeActive=true;bodyStrobeLevel=hornPullLevel;}
    }
    const bool bodyReleaseNow=(!bodyStrobeActive&&(s.extBody3e9Sent||s.horn3e9Sent));
    const bool bodyFlipped=(bodyStrobeActive&&(bodyStrobeLevel!=s.lastBodyStrobePullSent||!s.extBody3e9Sent));
    const bool hazardEdge=(emergHazardOn!=s.emergHazardSent);
    if(s.body.valid&&lightingAgeOkPure(now,s.body.ms,3000u)&&(bodyFlipped||bodyReleaseNow||hazardEdge||uint32_t(now-s.lastBodyAttempt)>=20u)&&
       (beam||requested||s.dynSent||bodyStrobeActive||bodyReleaseNow||emergHazardOn||s.emergHazardSent||apWiperOffNow)){
      sendBody=true;bodyOut.can_id=0x3e9u;bodyOut.can_dlc=8;memcpy(bodyOut.data,s.body.data,8);
      if(requested)lightingApplyDynamicBrakePure(bodyOut.data,true);
      if(emergHazardOn||s.emergHazardSent)lightingApplyHazard3E9Pure(bodyOut.data,emergHazardOn);
      if(lightingApWiperOffMode!=LIGHTING_AP_WIPER_OFF&&ap)lightingApplyApWiperOff3E9Pure(bodyOut.data);
      if(bodyStrobeActive){
        lightingApplyStrobeDecision3E9Pure(bodyOut.data,bodyStrobeLevel,lightingLowBeamFollowStrobe);
        extBodyNext=true;horn3e9Next=hornActiveNow;
        s.lastBodyStrobePullSent=bodyStrobeLevel;
        s.horn.releaseNeeded=false;s.strobeReleaseNeeded=false;s.ext.releaseNeeded=false;
      }else if(beam){
        lightingApplyApForcedHighBeamPure(bodyOut.data,true,true);
        if((bodyOut.data[0]&0x03u)==0u)bodyOut.data[0]=(uint8_t)(bodyOut.data[0]|0x01u);
        extBodyNext=true;horn3e9Next=false;
      }else{
        lightingApplyApForcedHighBeamPure(bodyOut.data,false,true);
        extBodyNext=false;horn3e9Next=false;
      }
      bodyCounter=(s.body.counter+1u)&15u;bodyOut.data[6]=(bodyOut.data[6]&15u)|(bodyCounter<<4);
      bodyOut.data[7]=teslaAdditiveChecksumPure(0x3e9u,bodyOut.data);s.lastBodyAttempt=now;
    }

    // C) 0x273 前后雾灯融合随动通路（后雾灯领航 + 倒车后雾灯 + 转向辅助前雾灯）
    if(s.vcCtrl.valid){
      const bool revRaw=lightingReverseRearFog&&gearMs!=0u&&lightingAgeOkPure(now,gearMs,1000u)&&gear==TESLA_GEAR_R;
      if(revRaw){
        uint32_t hold=now+250u;
        s.rearFogRevHoldUntilMs=hold?hold:1u;
      }else if(s.rearFogRevHoldUntilMs!=0u&&(int32_t)(now-s.rearFogRevHoldUntilMs)>=0){
        s.rearFogRevHoldUntilMs=0u;
      }
      const bool reverseDemand=lightingReverseRearFog&&s.rearFogRevHoldUntilMs!=0u;
      const bool steadyDemand=reverseDemand||lightingPilotMode==3u;
      const bool fogFbFresh=lightingAgeOkPure(now,s.rearFogLampMs,1500u);
      bool send273=false;
      const bool continuousBurst=(lightingPilotMode==4u&&s.rearFogContinuousActive);
      if(s.rearFogBurstEdges>0u||continuousBurst){
        s.rearFogUiZeroPending=false;s.rearFogHoldOffLeft=0u;
        if(s.lastRearFogEdgeMs==0u||uint32_t(now-s.lastRearFogEdgeMs)>=LIGHTING_REAR_FOG_HALF_PERIOD_MS){
          wantRearFogOn=continuousBurst?(s.lastRearFogEdgeMs==0u?!s.rearFogBurstLevel:!s.rearFogBurstLevel):((s.rearFogBurstEdges%2u)==0u);
          send273=true;isBurstEdge=true;
        }else if(uint32_t(now-s.lastRearFogAttempt)>=40u){
          wantRearFogOn=s.rearFogBurstLevel;
          send273=true;
        }
      }else if(steadyDemand){
        s.rearFogHoldOffLeft=0u;
        if(s.rearFogFollowPending){
          s.rearFogFollowPending=false;
          const bool stockOn=(s.vcCtrl.data[LIGHTING_273_D2]&LIGHTING_273_REAR_FOG_MASK)!=0u;
          const bool confirmedOn=fogFbFresh&&s.rearFogLampOn&&!s.rearFogUiZeroPending;
          if(!stockOn&&!confirmedOn){
            wantRearFogOn=true;s.rearFogUiZeroPending=false;send273=true;
          }
        }else{
          s.rearFogUiZeroPending=false;
        }
      }else if(lightingPilotMode==2u){
        s.rearFogUiZeroPending=false;s.rearFogHoldOffLeft=0u;s.rearFogWeAsserted=false;
        s.rearFogFollowPending=false;
        wantRearFogOn=(now%1000u)<450u;
        if(wantRearFogOn!=s.rearFogAsserted||uint32_t(now-s.lastRearFogAttempt)>=40u){
          send273=true;
        }
      }else if(s.rearFogWeAsserted||s.rearFogAsserted||s.rearFogHoldOffLeft>0u){
        s.rearFogUiZeroPending=false;
        if(s.rearFogLevelHold){
          if(s.rearFogHoldOffLeft==0u)s.rearFogHoldOffLeft=2u;
          wantRearFogOn=false;
          if(s.rearFogFollowPending){
            s.rearFogFollowPending=false;
            send273=true;fogHoldOffStep=true;
          }
        }else if(s.rearFogFollowPending){
          s.rearFogFollowPending=false;
          const bool stockOn=(s.vcCtrl.data[LIGHTING_273_D2]&LIGHTING_273_REAR_FOG_MASK)!=0u;
          const bool stillOn=fogFbFresh&&s.rearFogLampOn;
          if(stockOn||stillOn){
            if(s.rearFogTurnOffTries<3u){
              wantRearFogOn=false;send273=true;s.rearFogTurnOffTries++;
            }else{
              s.rearFogWeAsserted=false;s.rearFogAsserted=false;s.rearFogTurnOffTries=0u;
            }
          }else{
            s.rearFogWeAsserted=false;s.rearFogAsserted=false;s.rearFogTurnOffTries=0u;
          }
        }else if(fogFbFresh&&!s.rearFogLampOn){
          s.rearFogWeAsserted=false;s.rearFogAsserted=false;s.rearFogTurnOffTries=0u;
        }
      }

      // 转向辅助照明 & 前雾灯手动开关 & 前雾灯跟随爆闪（0x273 d0 bit3）
      bool fogFollowActive=false,fogFollowLevel=false;
      if(lightingFrontFogFollowStrobe){
        if(s.hs2.armed){fogFollowActive=true;fogFollowLevel=hs2Level;}
        else if(extHoldStrobe){fogFollowActive=true;fogFollowLevel=s.ext.holdStrobePull;}
        else if(extDoubleBurst){fogFollowActive=true;fogFollowLevel=s.ext.doubleBurstPull;}
        else if(hornActiveNow){fogFollowActive=true;fogFollowLevel=hornPullLevel;}
      }
      const bool notParked=gearMs!=0u&&lightingAgeOkPure(now,gearMs,1000u)&&(gear==TESLA_GEAR_D||gear==TESLA_GEAR_R||gear==TESLA_GEAR_N);
      const bool steerFresh=bodySnap.valid129&&lightingAgeOkPure(now,bodySnap.last129Ms,1000u);
      const bool turn3F5=bodySnap.valid3F5&&lightingAgeOkPure(now,bodySnap.last3F5Ms,1000u)&&(bodySnap.turnLeftOn||bodySnap.turnRightOn)&&!bodySnap.hazardOn;
      const bool cornerDemand=lightingCorneringWantPure(s.cornering,lightingCorneringFog,blinkerBusy||turn3F5,bodySnap.steeringDeciDeg,steerFresh,notParked,speedValid?speed:0);
      const bool frontFogSteadyDemand=lightingFrontFogManual||cornerDemand;
      const bool frontFogFbFresh=lightingAgeOkPure(now,s.cornering.lampMs,1500u);
      if(fogFollowActive){
        if((fogFollowLevel!=s.frontFogStrobeAsserted&&uint32_t(now-s.lastRearFogAttempt)>=10u)||
           (!s.frontFogStrobeSent&&uint32_t(now-s.lastRearFogAttempt)>=10u)||
           uint32_t(now-s.lastRearFogAttempt)>=40u){
          wantFrontFogOn=fogFollowLevel;touchFrontFog=true;send273=true;frontFogStrobeStep=true;
        }
      }else if(s.frontFogStrobeSent){
        if(uint32_t(now-s.lastRearFogAttempt)>=10u){
          wantFrontFogOn=frontFogSteadyDemand;touchFrontFog=true;send273=true;frontFogStrobeRelease=true;
        }
      }else if(frontFogSteadyDemand){
        s.cornering.holdOffLeft=0u;
        if(s.corneringFollowPending){
          s.corneringFollowPending=false;
          const bool stockOn=(s.vcCtrl.data[LIGHTING_273_D0]&LIGHTING_273_FRONT_FOG_MASK)!=0u;
          const bool confirmedOn=frontFogFbFresh&&s.cornering.lampOn;
          if(!stockOn&&!confirmedOn){wantFrontFogOn=true;touchFrontFog=true;send273=true;}
        }
      }else if(s.cornering.weAsserted||s.corneringAsserted||s.cornering.holdOffLeft>0u){
        if(s.cornering.levelHold){
          if(s.cornering.holdOffLeft==0u)s.cornering.holdOffLeft=2u;
          wantFrontFogOn=false;
          if(s.corneringFollowPending){s.corneringFollowPending=false;touchFrontFog=true;send273=true;cornerHoldOffStep=true;}
        }else if(s.corneringFollowPending){
          s.corneringFollowPending=false;
          const bool stockOn=(s.vcCtrl.data[LIGHTING_273_D0]&LIGHTING_273_FRONT_FOG_MASK)!=0u;
          const bool stillOn=frontFogFbFresh&&s.cornering.lampOn;
          if(stockOn||stillOn){
            if(s.cornering.turnOffTries<3u){wantFrontFogOn=false;touchFrontFog=true;send273=true;s.cornering.turnOffTries++;}
            else{s.cornering.weAsserted=false;s.corneringAsserted=false;s.cornering.turnOffTries=0u;}
          }else{s.cornering.weAsserted=false;s.corneringAsserted=false;s.cornering.turnOffTries=0u;}
        }else if(frontFogFbFresh&&!s.cornering.lampOn){
          s.cornering.weAsserted=false;s.corneringAsserted=false;s.cornering.turnOffTries=0u;
        }
      }

      // AP 强力模式：若 0x273 UI_wiperRequest == AUTO(2)，跟帧覆写为 OFF(1)（不碰手动挡 3..6）
      const bool apWiper273Need=(lightingApWiperOffMode==LIGHTING_AP_WIPER_DAS_AND_UI)&&ap&&lighting273IsWiperAutoPure(s.vcCtrl.data,s.vcCtrl.dlc);
      if(apWiper273Need&&s.apWiper273FollowPending){
        s.apWiper273FollowPending=false;
        touchWiper273=true;
        send273=true;
      }else if(!apWiper273Need){
        s.apWiper273FollowPending=false;
      }

      if(send273){
        sendFog=true;
        fogOut.can_id=LIGHTING_ID_VEHICLE_CONTROL;fogOut.can_dlc=s.vcCtrl.dlc>=3u?s.vcCtrl.dlc:8u;
        memcpy(fogOut.data,s.vcCtrl.data,8);
        if(s.rearFogBurstEdges>0u||continuousBurst||steadyDemand||lightingPilotMode==2u||s.rearFogWeAsserted||s.rearFogAsserted||fogHoldOffStep){
          fogOut.data[LIGHTING_273_D2]=wantRearFogOn
            ?(uint8_t)(fogOut.data[LIGHTING_273_D2]|LIGHTING_273_REAR_FOG_MASK)
            :(uint8_t)(fogOut.data[LIGHTING_273_D2]&~LIGHTING_273_REAR_FOG_MASK);
        }
        if(touchFrontFog){
          fogOut.data[LIGHTING_273_D0]=wantFrontFogOn
            ?(uint8_t)(fogOut.data[LIGHTING_273_D0]|LIGHTING_273_FRONT_FOG_MASK)
            :(uint8_t)(fogOut.data[LIGHTING_273_D0]&~LIGHTING_273_FRONT_FOG_MASK);
        }
        if(apWiper273Need){
          lightingApplyWiperOff273Pure(fogOut.data);
          touchWiper273=true;
        }
        s.lastRearFogAttempt=now;
      }
    }

    // D) 0x2D3 UI_solarData 倒车临时关闭外后视镜防眩目（仅 R 挡 + 夜间 + 已收到实车 0x2D3 时跟帧）
    const bool inReverseNow=gearMs!=0u&&lightingAgeOkPure(now,gearMs,1000u)&&gear==TESLA_GEAR_R;
    const bool solarFresh=s.solarValid&&lightingAgeOkPure(now,s.solarMs,5000u);
    const bool wantNoDim=lightingReverseNoDim&&inReverseNow&&solarFresh&&lightingSolarIsNightPure(s.solarData);
    s.reverseNoDimActive=wantNoDim;
    if(wantNoDim&&(s.solarFollowPending||uint32_t(now-s.lastSolarAttempt)>=200u)){
      s.solarFollowPending=false;
      sendSolar=true;
      solarOut.bus=s.solarBus;
      solarOut.can_id=LIGHTING_ID_SOLAR_DATA;
      solarOut.can_dlc=8u;
      memcpy(solarOut.data,s.solarData,8);
      lightingApplySolarDaytimePure(solarOut.data);
      s.lastSolarAttempt=now;
    }else if(!wantNoDim){
      s.solarFollowPending=false;
    }
  }
  portEXIT_CRITICAL(&lightingSettingsMux);
  if(sendBody){
    const esp_err_t result=p4CanSendFrame(&bodyOut);
    portENTER_CRITICAL(&lightingSettingsMux);
    if(result==ESP_OK){
      lightingTxOk++;
      s.body.counter=bodyCounter;s.body.sent=true;s.body.sentMs=now;memcpy(s.body.last,bodyOut.data,8);
      s.dynSent=requested;s.emergHazardSent=emergHazardOn;s.horn3e9Sent=horn3e9Next;s.extBody3e9Sent=extBodyNext;
      if(apWiperOffNow)s.apWiperTxCount++;
    }else lightingTxFail++;
    portEXIT_CRITICAL(&lightingSettingsMux);
  }
  if(sendSolar){
    const esp_err_t result=p4CanSendFrame(&solarOut);
    portENTER_CRITICAL(&lightingSettingsMux);
    if(result==ESP_OK){
      lightingTxOk++;
      s.solarSent=true;s.solarSentMs=now?now:1u;memcpy(s.solarLast,solarOut.data,8);
      s.reverseNoDimTxOk++;
    }else lightingTxFail++;
    portEXIT_CRITICAL(&lightingSettingsMux);
  }
  if(sendVcleft){
    const esp_err_t result=p4CanSendFrame(&vcleftOut);
    portENTER_CRITICAL(&lightingSettingsMux);
    if(result==ESP_OK){
      lightingTxOk++;
      s.vcleftMux1.sent=true;s.vcleftMux1.sentMs=now;memcpy(s.vcleftMux1.last,vcleftOut.data,8);
      s.vcleft3c2Sent=vcleftNextSent;s.lastVcleftPullSent=vcleftNextPull;
    }else lightingTxFail++;
    portEXIT_CRITICAL(&lightingSettingsMux);
  }
  if(sendStalk){
    const esp_err_t result=p4CanSendFrame(&stalkOut);
    portENTER_CRITICAL(&lightingSettingsMux);
    if(result==ESP_OK){
      lightingTxOk++;
      s.stalk.counter=stalkCounter;s.stalk.sent=true;s.stalk.sentMs=now;memcpy(s.stalk.last,stalkOut.data,stalkOut.can_dlc);
      s.lastStalkSentIdle=((stalkOut.data[1]>>4)&3u)==LIGHTING_249_HIGH_BEAM_IDLE;
      memcpy(s.stalkEchoRing[s.stalkEchoHead],stalkOut.data,4);
      s.stalkEchoMs[s.stalkEchoHead]=now?now:1u;
      s.stalkEchoHead=(uint8_t)((s.stalkEchoHead+1u)%6u);
      if(stalkTarget==STALK_AP1)lightingAp1PushSentPure(s.train);
      else if(stalkTarget==STALK_STROBE_REL)s.strobeReleaseNeeded=false;
      else if(stalkTarget==STALK_HORN_REL)s.horn.releaseNeeded=false;
      else if(stalkTarget==STALK_EXT_REL){s.ext.releaseNeeded=false;s.extStalk249Sent=false;}
    }else lightingTxFail++;
    portEXIT_CRITICAL(&lightingSettingsMux);
  }
  if(sendFog){
    const esp_err_t result=p4CanSendFrame(&fogOut);
    portENTER_CRITICAL(&lightingSettingsMux);
    if(result==ESP_OK){
      lightingTxOk++;
      s.vcCtrl.sent=true;s.vcCtrl.sentMs=now;memcpy(s.vcCtrl.last,fogOut.data,8);
      if(touchWiper273)s.apWiperTxCount++;
      s.rearFogAsserted=wantRearFogOn;
      if(touchFrontFog){
        if(frontFogStrobeStep){
          s.frontFogStrobeSent=true;
          s.frontFogStrobeAsserted=wantFrontFogOn;
        }else if(frontFogStrobeRelease){
          s.frontFogStrobeSent=false;
          s.frontFogStrobeAsserted=false;
          s.corneringAsserted=wantFrontFogOn;
          if(wantFrontFogOn){s.cornering.weAsserted=true;}
        }else{
          s.corneringAsserted=wantFrontFogOn;
          if(cornerHoldOffStep){
            if(s.cornering.holdOffLeft>0u)s.cornering.holdOffLeft--;
            if(s.cornering.holdOffLeft==0u){s.cornering.weAsserted=false;s.corneringAsserted=false;}
          }else if(wantFrontFogOn){
            s.cornering.weAsserted=true;
          }
        }
      }
      if(isBurstEdge){
        if(s.rearFogBurstEdges>0u)s.rearFogBurstEdges--;
        s.rearFogBurstLevel=wantRearFogOn;
        s.lastRearFogEdgeMs=now;
      }else if(fogHoldOffStep){
        if(s.rearFogHoldOffLeft>0u)s.rearFogHoldOffLeft--;
        if(s.rearFogHoldOffLeft==0u){s.rearFogWeAsserted=false;s.rearFogAsserted=false;}
      }else if(wantRearFogOn&&(lightingPilotMode==3u||s.rearFogRevHoldUntilMs!=0u)){
        s.rearFogWeAsserted=true;
      }else if(wantRearFogOn&&s.rearFogWeAsserted&&lightingPilotMode!=2u){
        s.rearFogTurnOffTries++;
        if(s.rearFogTurnOffTries>=3u){s.rearFogWeAsserted=false;s.rearFogAsserted=false;}
      }
    }else lightingTxFail++;
    portEXIT_CRITICAL(&lightingSettingsMux);
  }
  xSemaphoreGive(canTxBarrierMutex);
}
static void mppSpeedLimitService();
static void lightingTask(void*){for(;;){lightingService();mppSpeedLimitService();vTaskDelay(pdMS_TO_TICKS(5));}}

// Host integration: blink A lets the 0x249 route yield while strobe/AP owns it.
static bool lightingStrobeOwns249(){
  portENTER_CRITICAL(&lightingSettingsMux);
  const bool owned=lightingState.hs2.armed||lightingState.strobeReleaseNeeded||
                   lightingState.ext.holdStrobeActive||lightingState.ext.doubleBurstEdgesLeft>0u||
                   lightingState.ext.releaseNeeded;
  portEXIT_CRITICAL(&lightingSettingsMux);
  return owned;
}
