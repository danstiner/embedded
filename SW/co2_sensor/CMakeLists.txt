cmake_minimum_required(VERSION 3.20.0)
list(APPEND BOARD_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)
find_package(Zephyr HINTS $ENV{ZEPHYR_BASE})

if(CONFIG_APP_USE_MATTER AND CONFIG_APP_USE_ZIGBEE)
  message(FATAL_ERROR "Select exactly one of Matter or Zigbee, not both")
elseif(NOT CONFIG_APP_USE_MATTER AND NOT CONFIG_APP_USE_ZIGBEE)
  message(FATAL_ERROR "Select a radio: Matter (-DEXTRA_CONF_FILE=prj_extra_matter.conf -DSB_EXTRA_CONF_FILE=sysbuild_extra_matter.conf) or Zigbee (-DEXTRA_CONF_FILE=prj_extra_zigbee.conf -DEXTRA_DTC_OVERLAY_FILE=zigbee_partitions.overlay)")
endif()
if(CONFIG_APP_USE_ZIGBEE AND BOARD STREQUAL "bl54l15u_hygrometer")
  message(FATAL_ERROR "Zigbee is not offered on the battery board bl54l15u_hygrometer: use bl54l15u_usb_co2 or bl54l15u_devkit@2026v2")
endif()
if(NOT ((BOARD STREQUAL "bl54l15u_hygrometer" AND BOARD_REVISION STREQUAL "2026v3")
        OR BOARD STREQUAL "bl54l15u_usb_co2"
        OR (BOARD STREQUAL "bl54l15u_devkit" AND BOARD_REVISION STREQUAL "2026v2")))
  message(FATAL_ERROR "Unsupported board ${BOARD}@${BOARD_REVISION}: use bl54l15u_hygrometer@2026v3, bl54l15u_usb_co2 or bl54l15u_devkit@2026v2")
endif()

project(co2_sensor)
option(TIDY "Run clang-tidy during build" OFF)
if(TIDY)
  set_target_properties(app PROPERTIES
    C_CLANG_TIDY "clang-tidy"
    CXX_CLANG_TIDY "clang-tidy"
  )
endif()

# Define PINCTRL_STATE_OFF so the "off" pinctrl-names entry compiles.
# Must be visible to both our code and the I2C driver (which instantiates pinctrl).
zephyr_compile_definitions(PINCTRL_STATE_OFF=PINCTRL_STATE_PRIV_START)

target_include_directories(app PRIVATE src src/sensor)

# Shared sensor module (always built)
target_sources(app PRIVATE
  src/sensor/sensor_reading.cpp
)

# STCC4 CO2 sensor
target_sources_ifdef(CONFIG_STCC4_ENABLE app PRIVATE
  src/sensor/stcc4.cpp
)

# SCD43 CO2 sensor
target_sources_ifdef(CONFIG_SCD4X app PRIVATE
  src/sensor/scd4x_co2.cpp
)

if(CONFIG_APP_USE_MATTER)
  include(${ZEPHYR_CONNECTEDHOMEIP_MODULE_DIR}/config/nrfconnect/app/enable-gnu-std.cmake)
  include(${ZEPHYR_NRF_MODULE_DIR}/samples/matter/common/cmake/source_common.cmake)
  include(${ZEPHYR_NRF_MODULE_DIR}/samples/matter/common/cmake/data_model.cmake)
  include(${ZEPHYR_NRF_MODULE_DIR}/samples/matter/common/cmake/zap_helpers.cmake)
  ncs_get_zap_parent_dir(ZAP_PARENT_DIR)
  target_include_directories(app PRIVATE ${ZAP_PARENT_DIR})
  target_sources(app PRIVATE
    src/matter/main.cpp
    src/matter/app_task.cpp
  )
  # CO2 recalibration via Mode Select cluster.
  # zcl_callbacks.cpp provides the MatterPostAttributeChangeCallback override.
  target_sources_ifdef(CONFIG_APP_MATTER_CO2 app PRIVATE
    src/matter/co2_mode_manager.cpp
    src/matter/zcl_callbacks.cpp
  )
  # Only the STCC4 reports a sensor fault (a failed boot self-test).
  target_sources_ifdef(CONFIG_STCC4_ENABLE app PRIVATE
    src/matter/sensor_faults.cpp
  )
  ncs_configure_data_model()
endif()

if(CONFIG_APP_USE_ZIGBEE)
  # ZBOSS only builds this cluster under its test-only ZB_ALL_DEVICE_SUPPORT; the ZBOSS
  # sources and the app both need to see it.
  zephyr_compile_definitions(ZB_ZCL_SUPPORT_CLUSTER_CARBON_DIOXIDE_MEASUREMENT=1)
  target_sources(app PRIVATE src/zigbee/main.cpp)
endif()
