#pragma once
#include "../core/text_format_pure.h"
// This header is pulled in at the very top of web_api.h, before httpBoolArg exists.
static inline bool lightingHttpBool(const char *name,bool &out){
  if(!server.hasArg(name))return false;
  const String value=server.arg(name);
  return parseHttpBoolPure(value.c_str(),value.length(),out,HttpBoolPolicy::StrictAliases);
}
static void httpLightingStats(){
  const uint32_t now=millis();
  portENTER_CRITICAL(&lightingSettingsMux);
  const bool permission=lightingPermission,running=lightingState.run.running;
  const uint8_t brakeMode=lightingBrakeMode;
  const bool strobeGesture=lightingStrobeGesture,strobeActive=lightingState.hs2.armed;const uint16_t hsStepMs=lightingHsStepMs;
  const uint8_t pilotMode=lightingPilotMode;
  const bool reverseRearFog=lightingReverseRearFog;
  const bool hornFlash=lightingHornFlash;
  const bool hornActive=lightingState.horn.active;
  const bool rearFogBurstActive=lightingState.rearFogBurstEdges>0u||(lightingPilotMode==4u&&lightingState.rearFogContinuousActive);
  const bool rearFogLampOn=lightingState.rearFogLampOn&&lightingAgeOkPure(now,lightingState.rearFogLampMs,2000u);
  const bool rearFogTemplateReady=lightingState.vcCtrl.valid;
  const bool highBeamTemplateReady=lightingState.stalk.valid&&lightingAgeOkPure(now,lightingState.stalk.ms,1000u);
  const bool bodyTemplateReady=lightingState.body.valid&&lightingAgeOkPure(now,lightingState.body.ms,3000u);
  // 0x249 回环分类的诊断量：现场据此判断「爆闪停」是我们没发还是帧被自己过滤了。
  const uint8_t sccmCnt=lightingState.stalkSccmCounter;
  const bool sccmValid=lightingState.stalkSccmCounterValid,lastSentIdle=lightingState.lastStalkSentIdle;
  const uint32_t stalkAccepted=lightingState.stalkAccepted;
  const uint32_t echoDropped=lightingState.stalkEchoDropped;
  const uint32_t staleSkips=lightingState.stalkStaleSkips;
  const bool stalklessGesture=lightingStalklessGesture;
  const uint8_t doubleFlashCount=lightingDoubleFlashCount;
  const bool lowBeamFollow=lightingLowBeamFollowStrobe;
  const bool frontFogFollow=lightingFrontFogFollowStrobe;
  const bool corneringFog=lightingCorneringFog;
  const bool frontFogManual=lightingFrontFogManual;
  const bool extLatched=lightingState.ext.latchedHighBeam;
  const bool extHoldStrobe=lightingState.ext.holdStrobeActive;
  const bool corneringActive=lightingState.cornering.active;
  const uint8_t apWiperOffMode=lightingApWiperOffMode;
  const bool apWiperActive=lightingState.apWiperActive;
  const uint32_t apWiperTxCount=lightingState.apWiperTxCount;
  const uint8_t emergHazardKph=lightingEmergHazardKph;
  const bool emergHazardActive=lightingState.emergHazard.active;
  const uint32_t emergHazardTriggers=lightingState.emergHazard.triggerCount;
  const bool reverseNoDim=lightingReverseNoDim;
  const bool reverseNoDimActive=lightingState.reverseNoDimActive;
  const bool solarSeen=lightingState.solarValid&&lightingAgeOkPure(now,lightingState.solarMs,5000u);
  const uint8_t solarBus=lightingState.solarBus;
  const uint8_t solarSunUp=lightingSolarSunUpPure(lightingState.solarData);
  const int8_t solarElevDeg=lightingSolarElevDegPure(lightingState.solarData);
  const uint32_t reverseNoDimTxOk=lightingState.reverseNoDimTxOk;
  const uint32_t ok=lightingTxOk,fail=lightingTxFail;
  portEXIT_CRITICAL(&lightingSettingsMux);
  String json;JsonWriterArduino jw(json);jw.boolean("ok",true);jw.boolean("apForcedHighBeam",permission);
  jw.u32("dynamicBrakeMode",brakeMode);jw.boolean("running",running);jw.boolean("apActive",lightingApSnapshot(now));
  jw.boolean("stalkSupported",activeTurnSignalVariant==TURN_SIGNAL_STALK);
  jw.boolean("bodyTxSupported",P4_LIGHTING_BODY_TX_SUPPORTED());
  jw.boolean("strobeGesture",strobeGesture);jw.u32("hsStepMs",hsStepMs);
  jw.boolean("strobeActive",strobeActive);
  jw.u32("pilotMode",pilotMode);
  jw.boolean("reverseRearFog",reverseRearFog);
  jw.boolean("hornFlash",hornFlash);
  jw.boolean("hornActive",hornActive);
  jw.boolean("rearFogBurstActive",rearFogBurstActive);
  jw.boolean("rearFogLampOn",rearFogLampOn);
  jw.boolean("rearFogTemplateReady",rearFogTemplateReady);
  jw.boolean("highBeamTemplateReady",highBeamTemplateReady);
  jw.boolean("bodyTemplateReady",bodyTemplateReady);
  jw.u32("sccmCounter",sccmCnt);jw.boolean("sccmValid",sccmValid);
  jw.boolean("lastStalkSentIdle",lastSentIdle);
  jw.u32("stalkAccepted",stalkAccepted);jw.u32("stalkEchoDropped",echoDropped);
  jw.u32("strobeStaleSkips",staleSkips);
  jw.boolean("stalklessGesture",stalklessGesture);
  jw.u32("doubleFlashCount",doubleFlashCount);
  jw.boolean("lowBeamFollow",lowBeamFollow);
  jw.boolean("frontFogFollow",frontFogFollow);
  jw.boolean("corneringFog",corneringFog);
  jw.boolean("frontFogManual",frontFogManual);
  jw.boolean("extLatched",extLatched);
  jw.boolean("extHoldStrobe",extHoldStrobe);
  jw.boolean("corneringActive",corneringActive);
  jw.u32("apWiperOffMode",apWiperOffMode);jw.boolean("apWiperActive",apWiperActive);jw.u32("apWiperTxCount",apWiperTxCount);
  jw.u32("emergHazardKph",emergHazardKph);jw.boolean("emergHazardActive",emergHazardActive);jw.u32("emergHazardTriggers",emergHazardTriggers);
  jw.boolean("reverseNoDim",reverseNoDim);jw.boolean("reverseNoDimActive",reverseNoDimActive);
  jw.boolean("solarSeen",solarSeen);jw.string("solarBus",solarSeen?(solarBus==P4_BODY?"BODY":"CHASSIS"):"NONE");
  jw.u32("solarSunUp",solarSunUp);jw.i32("solarElevDeg",(int32_t)solarElevDeg);jw.u32("reverseNoDimTxOk",reverseNoDimTxOk);
  jw.u32("txOk",ok);jw.u32("txFail",fail);
  jw.finish();server.send(200,"application/json",json);
}
static void httpLightingUpdate(){
  portENTER_CRITICAL(&lightingSettingsMux);
  bool permission=lightingPermission;
  uint8_t mode=lightingBrakeMode;
  bool strobeGesture=lightingStrobeGesture;
  uint16_t hsStepMs=lightingHsStepMs;
  uint8_t pilotMode=lightingPilotMode;
  bool reverseRearFog=lightingReverseRearFog;
  bool hornFlash=lightingHornFlash;
  bool stalklessGesture=lightingStalklessGesture;
  uint8_t doubleFlashCount=lightingDoubleFlashCount;
  bool lowBeamFollow=lightingLowBeamFollowStrobe;
  bool frontFogFollow=lightingFrontFogFollowStrobe;
  bool corneringFog=lightingCorneringFog;
  bool frontFogManual=lightingFrontFogManual;
  uint8_t apWiperOffMode=lightingApWiperOffMode;
  uint8_t emergHazardKph=lightingEmergHazardKph;
  bool reverseNoDim=lightingReverseNoDim;
  portEXIT_CRITICAL(&lightingSettingsMux);
  const bool hasAp=server.hasArg("apForcedHighBeam");
  const bool hasBrake=server.hasArg("dynamicBrakeMode");
  const bool hasStrobeGesture=server.hasArg("strobeGesture");
  const bool hasHsStep=server.hasArg("hsStepMs");
  const bool hasStrobeActive=server.hasArg("strobeActive");
  const bool hasPilotMode=server.hasArg("pilotMode");
  const bool hasRevFog=server.hasArg("reverseRearFog");
  const bool hasHornFlash=server.hasArg("hornFlash");
  const bool hasBurst=server.hasArg("rearFogBurst");
  const bool hasStalklessGesture=server.hasArg("stalklessGesture");
  const bool hasDoubleFlash=server.hasArg("doubleFlashCount");
  const bool hasLowBeamFollow=server.hasArg("lowBeamFollow");
  const bool hasFrontFogFollow=server.hasArg("frontFogFollow");
  const bool hasCorneringFog=server.hasArg("corneringFog");
  const bool hasFrontFogManual=server.hasArg("frontFogManual");
  const bool hasApWiper=server.hasArg("apWiperOffMode");
  const bool hasEmergHazard=server.hasArg("emergHazardKph");
  const bool hasReverseNoDim=server.hasArg("reverseNoDim");
  if(!hasAp&&!hasBrake&&!hasStrobeGesture&&!hasHsStep&&!hasStrobeActive&&!hasPilotMode&&!hasRevFog&&!hasHornFlash&&!hasBurst&&
     !hasStalklessGesture&&!hasDoubleFlash&&!hasLowBeamFollow&&!hasFrontFogFollow&&!hasCorneringFog&&!hasFrontFogManual&&
     !hasApWiper&&!hasEmergHazard&&!hasReverseNoDim){
    server.send(400,"application/json","{\"error\":\"no-setting\"}");return;
  }
  if(hasAp&&!lightingHttpBool("apForcedHighBeam",permission)){server.send(400,"application/json","{\"error\":\"invalid-permission\"}");return;}
  if(hasBrake){
    const String value=server.arg("dynamicBrakeMode");
    if(value!="0"&&value!="1"&&value!="2"){server.send(400,"application/json","{\"error\":\"invalid-brake-mode\"}");return;}
    mode=(uint8_t)value.toInt();
  }
  if(hasStrobeGesture&&!lightingHttpBool("strobeGesture",strobeGesture)){server.send(400,"application/json","{\"error\":\"invalid-strobe-gesture\"}");return;}
  if(hasHsStep){
    const String value=server.arg("hsStepMs");
    const long v=value.toInt();
    if(v<(long)LIGHTING_HS_STEP_MIN_MS||v>(long)LIGHTING_HS_STEP_MAX_MS){server.send(400,"application/json","{\"error\":\"invalid-hs-step\"}");return;}
    hsStepMs=(uint16_t)v;
  }
  bool strobeActiveReq=false;
  if(hasStrobeActive&&!lightingHttpBool("strobeActive",strobeActiveReq)){server.send(400,"application/json","{\"error\":\"invalid-strobe-active\"}");return;}
  if(hasPilotMode){
    const String value=server.arg("pilotMode");
    if(value!="0"&&value!="1"&&value!="2"&&value!="3"&&value!="4"){server.send(400,"application/json","{\"error\":\"invalid-pilot-mode\"}");return;}
    pilotMode=(uint8_t)value.toInt();
  }
  if(hasRevFog&&!lightingHttpBool("reverseRearFog",reverseRearFog)){server.send(400,"application/json","{\"error\":\"invalid-reverse-rear-fog\"}");return;}
  if(hasHornFlash&&!lightingHttpBool("hornFlash",hornFlash)){server.send(400,"application/json","{\"error\":\"invalid-horn-flash\"}");return;}
  if(hasStalklessGesture&&!lightingHttpBool("stalklessGesture",stalklessGesture)){server.send(400,"application/json","{\"error\":\"invalid-stalkless-gesture\"}");return;}
  if(hasDoubleFlash){
    const String value=server.arg("doubleFlashCount");
    const uint8_t c=(uint8_t)value.toInt();
    if(value!="0"&&c!=2u&&c!=3u&&c!=5u&&c!=7u){server.send(400,"application/json","{\"error\":\"invalid-double-flash\"}");return;}
    doubleFlashCount=c;
  }
  if(hasLowBeamFollow&&!lightingHttpBool("lowBeamFollow",lowBeamFollow)){server.send(400,"application/json","{\"error\":\"invalid-low-beam-follow\"}");return;}
  if(hasFrontFogFollow&&!lightingHttpBool("frontFogFollow",frontFogFollow)){server.send(400,"application/json","{\"error\":\"invalid-front-fog-follow\"}");return;}
  if(hasCorneringFog&&!lightingHttpBool("corneringFog",corneringFog)){server.send(400,"application/json","{\"error\":\"invalid-cornering-fog\"}");return;}
  if(hasFrontFogManual&&!lightingHttpBool("frontFogManual",frontFogManual)){server.send(400,"application/json","{\"error\":\"invalid-front-fog-manual\"}");return;}
  if(hasApWiper){
    const String value=server.arg("apWiperOffMode");
    if(value!="0"&&value!="1"&&value!="2"){server.send(400,"application/json","{\"error\":\"invalid-ap-wiper\"}");return;}
    apWiperOffMode=(uint8_t)value.toInt();
  }
  if(hasEmergHazard){
    const String value=server.arg("emergHazardKph");
    if(value!="0"&&value!="40"&&value!="50"&&value!="60"){server.send(400,"application/json","{\"error\":\"invalid-emerg-hazard\"}");return;}
    emergHazardKph=(uint8_t)value.toInt();
  }
  if(hasReverseNoDim&&!lightingHttpBool("reverseNoDim",reverseNoDim)){server.send(400,"application/json","{\"error\":\"invalid-reverse-no-dim\"}");return;}
  bool burstReq=false;
  if(hasBurst&&!lightingHttpBool("rearFogBurst",burstReq)){server.send(400,"application/json","{\"error\":\"invalid-rear-fog-burst\"}");return;}
  if((hasAp&&permission&&!P4_LIGHTING_BODY_TX_SUPPORTED())||((hasStrobeGesture||hasHsStep||hasStrobeActive||hasPilotMode||hasRevFog||hasHornFlash||hasBurst||hasStalklessGesture||hasDoubleFlash||hasLowBeamFollow||hasFrontFogFollow||hasCorneringFog||hasFrontFogManual||hasApWiper||hasEmergHazard||hasReverseNoDim)&&!P4_LIGHTING_BODY_TX_SUPPORTED())){
    server.send(409,"application/json","{\"error\":\"body-tx-unsupported\"}");return;
  }
  if(hasAp||hasBrake||hasStrobeGesture||hasPilotMode||hasRevFog||hasHornFlash){
    if(!lightingSettingsSaveAll(permission,mode,strobeGesture,pilotMode,reverseRearFog,hornFlash)){server.send(503,"application/json","{\"error\":\"save-failed-or-busy\"}");return;}
  }
  if(hasStalklessGesture||hasDoubleFlash||hasLowBeamFollow||hasFrontFogFollow||hasCorneringFog||hasFrontFogManual){
    if(!lightingExtSettingsSave(stalklessGesture,doubleFlashCount,lowBeamFollow,corneringFog,frontFogFollow,frontFogManual)){server.send(503,"application/json","{\"error\":\"save-failed-or-busy\"}");return;}
  }
  if(hasApWiper||hasEmergHazard||hasReverseNoDim){
    if(!lightingExt2SettingsSave(apWiperOffMode,emergHazardKph,reverseNoDim)){server.send(503,"application/json","{\"error\":\"save-failed-or-busy\"}");return;}
  }
  if(hasHsStep&&!lightingHsStepSave(hsStepMs)){server.send(503,"application/json","{\"error\":\"save-failed-or-busy\"}");return;}
  if(hasStrobeActive&&!lightingSetStrobeActive(strobeActiveReq)){
    server.send(409,"application/json","{\"error\":\"body-tx-unsupported\"}");return;
  }
  if(hasBurst&&burstReq&&!lightingTriggerRearFogBurst()){
    server.send(409,"application/json","{\"error\":\"body-tx-unsupported\"}");return;
  }
  httpLightingStats();
}

// Embedded lighting snapshot for /api/feifan/status (single-request diagnostics).
static String lightingConfigJson(){
  const uint32_t now=millis();
  portENTER_CRITICAL(&lightingSettingsMux);
  const bool permission=lightingPermission,running=lightingState.run.running;
  const uint8_t brakeMode=lightingBrakeMode;
  const bool strobeGesture=lightingStrobeGesture,strobeActive=lightingState.hs2.armed;const uint16_t hsStepMs=lightingHsStepMs;
  const uint8_t pilotMode=lightingPilotMode;
  const bool reverseRearFog=lightingReverseRearFog;
  const bool hornFlash=lightingHornFlash;
  const bool hornActive=lightingState.horn.active;
  const bool rearFogBurstActive=lightingState.rearFogBurstEdges>0u||(lightingPilotMode==4u&&lightingState.rearFogContinuousActive);
  const bool rearFogLampOn=lightingState.rearFogLampOn&&lightingAgeOkPure(now,lightingState.rearFogLampMs,2000u);
  const bool rearFogTemplateReady=lightingState.vcCtrl.valid;
  const bool highBeamTemplateReady=lightingState.stalk.valid&&lightingAgeOkPure(now,lightingState.stalk.ms,1000u);
  const uint32_t ok=lightingTxOk,fail=lightingTxFail;
  portEXIT_CRITICAL(&lightingSettingsMux);
  String json;JsonWriterArduino jw(json);
  jw.boolean("apForcedHighBeam",permission);jw.u32("dynamicBrakeMode",brakeMode);jw.boolean("running",running);
  jw.boolean("strobeGesture",strobeGesture);jw.u32("hsStepMs",hsStepMs);jw.boolean("strobeActive",strobeActive);jw.u32("pilotMode",pilotMode);
  jw.boolean("reverseRearFog",reverseRearFog);jw.boolean("hornFlash",hornFlash);jw.boolean("hornActive",hornActive);
  jw.boolean("rearFogBurstActive",rearFogBurstActive);jw.boolean("rearFogLampOn",rearFogLampOn);
  jw.boolean("rearFogTemplateReady",rearFogTemplateReady);jw.boolean("highBeamTemplateReady",highBeamTemplateReady);
  jw.u32("txOk",ok);jw.u32("txFail",fail);jw.finish();return json;
}
