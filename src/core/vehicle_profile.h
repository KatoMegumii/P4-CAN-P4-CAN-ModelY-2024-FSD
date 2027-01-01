#pragma once
#include <stdint.h>
#include "../fsd/tsl9_hands_on_0x399_pure.h"

// Customized exclusively for 2024 Tesla Model Y (Legacy body, HW4.0, physical stalks)
// with standard 3-bus CAN topology: CAN 1 = BODY, CAN 2 = CHASSIS, CAN 3 = PARTY.

enum VehicleProfileId : uint8_t {
  VEHICLE_PROFILE_NONE = 0,
  VEHICLE_MODEL_Y_LEGACY = 3
};

enum VehicleCanTopology : uint8_t {
  VEHICLE_TOPOLOGY_NONE = 0,
  VEHICLE_TOPOLOGY_TRIPLE_STANDARD = 2
};

enum TurnSignalVariant : uint8_t {
  TURN_SIGNAL_UNSET = 0,
  TURN_SIGNAL_STALK = 1
};

struct VehicleProfileSpec {
  VehicleProfileId id;
  const char *name;
  VehicleCanTopology defaultTopology;
  TurnSignalVariant defaultTurn;
};

static inline const VehicleProfileSpec *vehicleProfileSpec(uint8_t id) {
  static const VehicleProfileSpec kModelY2024Hw4 = {
    VEHICLE_MODEL_Y_LEGACY, "Model Y 2024 HW4.0", VEHICLE_TOPOLOGY_TRIPLE_STANDARD, TURN_SIGNAL_STALK
  };
  return id == VEHICLE_MODEL_Y_LEGACY ? &kModelY2024Hw4 : nullptr;
}

static inline bool vehicleProfileValid(uint8_t id) {
  return id == VEHICLE_MODEL_Y_LEGACY;
}

static inline VehicleCanTopology vehicleProfileDefaultTopology(uint8_t id) {
  return id == VEHICLE_MODEL_Y_LEGACY ? VEHICLE_TOPOLOGY_TRIPLE_STANDARD : VEHICLE_TOPOLOGY_NONE;
}

static inline bool vehicleProfileTopologyValid(uint8_t id, uint8_t topology) {
  return id == VEHICLE_MODEL_Y_LEGACY && topology == VEHICLE_TOPOLOGY_TRIPLE_STANDARD;
}

static inline TurnSignalVariant vehicleProfileDefaultTurn(uint8_t id) {
  return id == VEHICLE_MODEL_Y_LEGACY ? TURN_SIGNAL_STALK : TURN_SIGNAL_UNSET;
}

static inline bool vehicleProfileCanAIsBody(uint8_t id, uint8_t topology) {
  return vehicleProfileTopologyValid(id, topology);
}

static inline bool vehicleProfileCanBIsChassis(uint8_t id, uint8_t topology) {
  return vehicleProfileTopologyValid(id, topology);
}

static inline bool vehicleProfileTsl9InputSupported(uint8_t id, uint8_t topology) {
  return vehicleProfileTopologyValid(id, topology);
}

static inline bool vehicleProfileTsl9InputOnBodyCanA(uint8_t id, uint8_t topology) {
  return vehicleProfileTopologyValid(id, topology);
}

static inline bool vehicleProfileNagTorqueSupported(uint8_t id, uint8_t topology) {
  return vehicleProfileTopologyValid(id, topology);
}

static inline bool vehicleProfileIsaSuppressionSupported(uint8_t id, uint8_t topology) {
  return vehicleProfileTopologyValid(id, topology);
}

static inline bool vehicleProfileNagTsl9Supported(uint8_t id, uint8_t topology) {
  return vehicleProfileTopologyValid(id, topology);
}

static inline bool vehicleProfileLegacyTsl9RouteSelectable(uint8_t id, uint8_t topology) {
  return vehicleProfileTopologyValid(id, topology);
}

static inline bool vehicleProfileNagTsl9OnBody39B(
    uint8_t id, uint8_t topology, uint8_t legacyRoute) {
  return vehicleProfileTopologyValid(id, topology) &&
      tsl9LegacyRouteSanitizePure(legacyRoute) == TSL9_LEGACY_ROUTE_BODY_39B_PURE;
}

static inline bool vehicleProfileNagTsl9OnBody39B(uint8_t id, uint8_t topology) {
  return vehicleProfileNagTsl9OnBody39B(id, topology, TSL9_LEGACY_ROUTE_DEFAULT_PURE);
}

static inline bool vehicleProfileNagSupported(uint8_t id, uint8_t topology) {
  return vehicleProfileTopologyValid(id, topology);
}

static inline bool vehicleProfileEuUnlockSupported(uint8_t id, uint8_t topology) {
  return vehicleProfileTopologyValid(id, topology);
}

static inline bool vehicleProfileDmsNagSupported(uint8_t id, uint8_t topology) {
  return vehicleProfileTopologyValid(id, topology);
}

static inline bool vehicleProfileBodyControlsSupported(uint8_t id, uint8_t topology) {
  return vehicleProfileTopologyValid(id, topology);
}

static inline bool vehicleProfilePedalMapSupported(uint8_t id, uint8_t topology) {
  return vehicleProfileTopologyValid(id, topology);
}

static inline bool vehicleProfileApDriveProfileSupported(uint8_t id, uint8_t topology) {
  return vehicleProfileTopologyValid(id, topology);
}

static inline bool vehicleProfileVehicleBusSupported(uint8_t id, uint8_t topology) {
  return vehicleProfileTopologyValid(id, topology);
}

static inline bool vehicleProfileVehicleBusOnCanA(uint8_t id, uint8_t topology) {
  return vehicleProfileTopologyValid(id, topology);
}

static inline bool vehicleProfileVehicleBusOnCanB(uint8_t id, uint8_t topology) {
  (void)id; (void)topology;
  return false;
}

static inline bool vehicleProfilePreheatSupported(uint8_t id, uint8_t topology) {
  return vehicleProfileTopologyValid(id, topology);
}

static inline bool vehicleProfileNagGateDependsOnCanB(uint8_t id, uint8_t topology) {
  return vehicleProfileTopologyValid(id, topology);
}

static inline bool vehicleProfileTurnValid(uint8_t id, uint8_t topology, uint8_t turn) {
  return vehicleProfileTopologyValid(id, topology) && turn == TURN_SIGNAL_STALK;
}

static inline TurnSignalVariant vehicleProfileResolvedTurn(uint8_t id, uint8_t topology, uint8_t storedTurn) {
  (void)storedTurn;
  return vehicleProfileTopologyValid(id, topology) ? TURN_SIGNAL_STALK : TURN_SIGNAL_UNSET;
}

static inline const char *vehicleProfileName(uint8_t id) {
  return id == VEHICLE_MODEL_Y_LEGACY ? "Model Y 2024 HW4.0" : "UNSET";
}

static inline const char *vehicleProfileTopologyName(uint8_t topology) {
  return topology == VEHICLE_TOPOLOGY_TRIPLE_STANDARD ? "BODY + CHASSIS + PARTY" : "DISABLED";
}

static inline const char *vehicleProfileCanAName(uint8_t id, uint8_t topology) {
  return vehicleProfileTopologyValid(id, topology) ? "BODY" : "DISABLED";
}

static inline const char *vehicleProfileCanBName(uint8_t id, uint8_t topology) {
  return vehicleProfileTopologyValid(id, topology) ? "CHASSIS" : "DISABLED";
}

static inline const char *turnSignalVariantName(uint8_t turn) {
  return turn == TURN_SIGNAL_STALK ? "STALK" : "N/A";
}

#ifdef ARDUINO
#include "nvs_checked.h"
static constexpr const char *VEHICLE_PROFILE_NAMESPACE = "v3profile";
static constexpr const char *VEHICLE_PROFILE_KEY = "profile";
static constexpr const char *VEHICLE_TOPOLOGY_KEY = "topology";
static constexpr const char *VEHICLE_TURN_KEY = "turn";
static constexpr const char *VEHICLE_UNIVERSAL_INIT_KEY = "univInit";
static constexpr const char *VEHICLE_MIGRATION_NOTICE_KEY = "migNotice";

// Fixed at boot for 2024 Model Y HW4.0 — no multi-vehicle selection setup needed.
static volatile uint8_t activeVehicleProfile = VEHICLE_MODEL_Y_LEGACY;
static volatile uint8_t activeVehicleTopology = VEHICLE_TOPOLOGY_TRIPLE_STANDARD;
static volatile uint8_t activeTurnSignalVariant = TURN_SIGNAL_STALK;
static volatile bool vehicleProfileSetupMode = false;
static volatile bool vehicleProfileMigrationNotice = false;
static volatile bool vehicleProfileNvsError = false;

static inline constexpr bool activeCanAIsBody() { return true; }
static inline constexpr bool activeCanBIsChassis() { return true; }
static inline constexpr bool activeProfileTsl9InputSupported() { return true; }
static inline constexpr bool activeProfileTsl9InputOnBodyCanA() { return true; }
static inline constexpr bool activeProfileNagSupported() { return true; }
static inline constexpr bool activeProfileNagTorqueSupported() { return true; }
static inline constexpr bool activeProfileIsaSuppressionSupported() { return true; }
static inline constexpr bool activeProfileNagTsl9Supported() { return true; }
static inline constexpr bool activeProfileBodyControlsSupported() { return true; }
static inline constexpr bool activeProfilePedalMapSupported() { return true; }
static inline constexpr bool activeProfileApDriveProfileSupported() { return true; }
static inline constexpr bool activeProfilePreheatSupported() { return true; }
static inline constexpr bool activeProfileVehicleBusOnCanA() { return true; }
static inline constexpr bool activeProfileVehicleBusOnCanB() { return false; }
static inline constexpr bool activeProfileNagGateDependsOnCanB() { return true; }
static inline constexpr bool activeProfileEuUnlockSupported() { return true; }
static inline constexpr bool activeProfileDmsNagSupported() { return true; }
static inline const char *activeProfileCanAName() { return "BODY"; }
static inline const char *activeProfileCanBName() { return "CHASSIS"; }

static bool vehicleProfileEnsureFixedModelY2024() {
  activeVehicleProfile = VEHICLE_MODEL_Y_LEGACY;
  activeVehicleTopology = VEHICLE_TOPOLOGY_TRIPLE_STANDARD;
  activeTurnSignalVariant = TURN_SIGNAL_STALK;
  vehicleProfileSetupMode = false;
  vehicleProfileMigrationNotice = false;

  Preferences p;
  if (!p.begin(VEHICLE_PROFILE_NAMESPACE, false)) return false;
  const bool ok1 = p.putBool(VEHICLE_UNIVERSAL_INIT_KEY, true) > 0;
  const bool ok2 = p.putUChar(VEHICLE_PROFILE_KEY, VEHICLE_MODEL_Y_LEGACY) > 0;
  const bool ok3 = p.putUChar(VEHICLE_TOPOLOGY_KEY, VEHICLE_TOPOLOGY_TRIPLE_STANDARD) > 0;
  const bool ok4 = p.putUChar(VEHICLE_TURN_KEY, TURN_SIGNAL_STALK) > 0;
  const bool ok5 = p.putBool(VEHICLE_MIGRATION_NOTICE_KEY, false) > 0;
  p.end();
  return ok1 && ok2 && ok3 && ok4 && ok5;
}

#endif
