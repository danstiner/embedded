cmake_minimum_required(VERSION 3.20.0)
list(APPEND BOARD_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)
find_package(Zephyr HINTS $ENV{ZEPHYR_BASE})
project(hygrometer)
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

# STCC4 CO2 sensor (2026v3 hardware)
target_sources_ifdef(CONFIG_STCC4_ENABLE app PRIVATE
  src/sensor/stcc4.cpp
)

# Leak sensor: one-way front end (2026v4) or two-way (2026v5), as the devicetree describes
if(CONFIG_APP_LEAK_SENSOR_BIDIR)
  target_sources(app PRIVATE src/sensor/leak_bidir.cpp)
elseif(CONFIG_APP_LEAK_SENSOR)
  target_sources(app PRIVATE src/sensor/leak.cpp)
endif()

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
  # CO2 recalibration via Mode Select cluster (2026v3 / STCC4 only).
  # zcl_callbacks.cpp provides the MatterPostAttributeChangeCallback override; on
  # v4 the SDK's weak no-op default is used instead.
  target_sources_ifdef(CONFIG_APP_MATTER_CO2 app PRIVATE
    src/matter/co2_mode_manager.cpp
    src/matter/sensor_faults.cpp
    src/matter/zcl_callbacks.cpp
  )
  ncs_configure_data_model()
else()
  target_sources(app PRIVATE
    src/bthome/main.cpp
    src/bthome/led_svc.cpp
  )
  # CO2 forced-recalibration GATT service — only useful with an STCC4 present.
  target_sources_ifdef(CONFIG_STCC4_ENABLE app PRIVATE
    src/bthome/co2_cal_svc.cpp
  )
endif()
