SRC := ../../lib/pc_core/src
CODEC := ../../src/ds3231_time.cpp ../../src/lagos_time.cpp ../../src/battery_alert_policy.cpp \
	../../src/memory_byte_store.cpp ../../src/slot_log.cpp ../../src/sd_log.cpp \
	../../src/serial_spool.cpp ../../src/ac_energy_log.cpp ../../src/diag_blackbox.cpp \
	../../src/ac_output_policy.cpp ../../src/ac_output_settings.cpp ../../src/battery_settings.cpp \
	../../src/ac_energy_today.cpp ../../src/stm_energy.cpp ../../src/jbd_bms.cpp ../../src/grid_sense.cpp ../../src/dsp_thermal.cpp ../../src/pzem_v3.cpp
CXXFLAGS ?= -std=c++17 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -Wno-missing-field-initializers
INC := -I$(SRC) -I../../include
# Same feature flags as the product images (2.5.40: ESP-NOW sockets, LoRa off), for compile-time BMS selection checks.
DSP_FLAGS := -DPOWERCELL_DSP011=1 -DFEATURE_STM32=0 -DFEATURE_LORA=0 -DFEATURE_ESPNOW_SOCKETS=1 -DFEATURE_BAT_SENSE_ADC=0 -DDSP_BMS_UART_SWAP=0
V02_FLAGS := -DPOWERCELL_BOARD_V02=1
CFGFLAGS := -std=c++17 -Wall -Wextra -Werror -I../../include
all: run
host_tests: test_main.cpp $(wildcard $(SRC)/*.cpp) $(wildcard $(SRC)/*.h) $(CODEC)
	$(CXX) $(CXXFLAGS) -DPC_LIVE_STM03 $(INC) test_main.cpp $(wildcard $(SRC)/*.cpp) $(CODEC) -o $@
# JBD-image host tests (2.5.35): same sources built with POWERCELL_BMS_JBD=1, so the
# JBD-only alarm names (bits 24..26) and the events they raise are tested as shipped.
jbd_host_tests: test_jbd_image.cpp $(wildcard $(SRC)/*.cpp) $(wildcard $(SRC)/*.h) ../../src/jbd_bms.cpp
	$(CXX) $(CXXFLAGS) -DPOWERCELL_BMS_JBD=1 $(INC) test_jbd_image.cpp $(wildcard $(SRC)/*.cpp) ../../src/jbd_bms.cpp -o $@
# Compile-only, every DSP rating and STM board, both drivers. 2.5.36 images: JK-PB 115200 RX17/TX16 (JBD 9600 still checked as selectable).
check_dsp_bms:
	$(CXX) $(CFGFLAGS) $(DSP_FLAGS) -DDSP_BMS_JKPB=1 -DPOWERCELL_FACTORY_RATED_ACTIVE_W=5000 -DEXPECT_DSP_JKPB test_dsp_bms_config.cpp -o check_dsp_bms_5kw
	$(CXX) $(CFGFLAGS) $(DSP_FLAGS) -DDSP_BMS_JKPB=1 -DPOWERCELL_FACTORY_RATED_ACTIVE_W=3500 -DEXPECT_DSP_JKPB test_dsp_bms_config.cpp -o check_dsp_bms_35kw
	$(CXX) $(CFGFLAGS) $(DSP_FLAGS) -DDSP_BMS_JKPB=1 -DPOWERCELL_FACTORY_RATED_ACTIVE_W=1500 -DEXPECT_DSP_JKPB test_dsp_bms_config.cpp -o check_dsp_bms_15kw
	$(CXX) $(CFGFLAGS) $(DSP_FLAGS) -DDSP_BMS_JKPB=0 -DPOWERCELL_BMS_JBD=1 -DPOWERCELL_FACTORY_RATED_ACTIVE_W=5000 -DEXPECT_DSP_JBD test_dsp_bms_config.cpp -o check_dsp_bms_jbd
	$(CXX) $(CFGFLAGS) $(DSP_FLAGS) -DDSP_BMS_JKPB=0 -DPOWERCELL_BMS_JBD=1 -DPOWERCELL_FACTORY_RATED_ACTIVE_W=3500 -DEXPECT_DSP_JBD test_dsp_bms_config.cpp -o check_dsp_bms_jbd35
	$(CXX) $(CFGFLAGS) $(DSP_FLAGS) -DDSP_BMS_JKPB=0 -DPOWERCELL_BMS_JBD=1 -DPOWERCELL_FACTORY_RATED_ACTIVE_W=1500 -DEXPECT_DSP_JBD test_dsp_bms_config.cpp -o check_dsp_bms_jbd15
	$(CXX) $(CFGFLAGS) -DEXPECT_STM_JKPB test_dsp_bms_config.cpp -o check_dsp_bms_stm
	$(CXX) $(CFGFLAGS) -DPOWERCELL_BMS_JBD=1 -DEXPECT_STM_JBD test_dsp_bms_config.cpp -o check_dsp_bms_stm_jbd
	$(CXX) $(CFGFLAGS) $(V02_FLAGS) -DEXPECT_STM_V02 test_dsp_bms_config.cpp -o check_v02_jk
	$(CXX) $(CFGFLAGS) $(V02_FLAGS) -DPOWERCELL_BMS_JBD=1 -DEXPECT_STM_V02 test_dsp_bms_config.cpp -o check_v02_jbd
	$(CXX) $(CFGFLAGS) $(V02_FLAGS) -DFEATURE_LORA=0 -DFEATURE_ESPNOW_SOCKETS=1 -DEXPECT_STM_V02 test_dsp_bms_config.cpp -o check_v02_espnow
	! $(CXX) $(CFGFLAGS) $(DSP_FLAGS) -DPOWERCELL_BOARD_V02=1 -DDSP_BMS_JKPB=1 -DEXPECT_DSP_JKPB test_dsp_bms_config.cpp -o /dev/null 2>/dev/null
	! $(CXX) $(CFGFLAGS) -DPOWERCELL_BMS_JK_CAN=1 -DEXPECT_STM_JKPB test_dsp_bms_config.cpp -o /dev/null 2>/dev/null
	! $(CXX) $(CFGFLAGS) -DPOWERCELL_BOARD_V02=1 -DFEATURE_SD_PROBE=1 -DEXPECT_STM_V02 test_dsp_bms_config.cpp -o /dev/null 2>/dev/null
	! $(CXX) $(CFGFLAGS) -DPOWERCELL_BOARD_V02=1 -DFEATURE_BAT_SENSE_ADC=1 -DEXPECT_STM_V02 test_dsp_bms_config.cpp -o /dev/null 2>/dev/null
	! $(CXX) $(CFGFLAGS) $(DSP_FLAGS) -DDSP_BMS_JKPB=1 -DPOWERCELL_BMS_JBD=1 -DEXPECT_DSP_JBD test_dsp_bms_config.cpp -o /dev/null 2>/dev/null
	./check_dsp_bms_5kw
	./check_dsp_bms_35kw
	./check_dsp_bms_15kw
	./check_dsp_bms_jbd
	./check_dsp_bms_jbd35
	./check_dsp_bms_jbd15
	./check_dsp_bms_stm
	./check_dsp_bms_stm_jbd
	./check_v02_jk
	./check_v02_jbd
	./check_v02_espnow
# 2.5.42 LoRa socket link: collector parser/builder vs the AcePlug LoRa socket 1.0.3-lora source (aceplug-lora-firmware).
lora_socket_compat: test_lora_socket_compat.cpp $(SRC)/lora_socket_proto.cpp lora_socket_compat.sh
	sh ./lora_socket_compat.sh
run: host_tests jbd_host_tests check_dsp_bms lora_socket_compat
	./host_tests
	./jbd_host_tests
clean:
	rm -f lora_socket_compat host_tests jbd_host_tests check_dsp_bms_jbd35 check_dsp_bms_jbd15 check_dsp_bms_stm_jbd check_dsp_bms_5kw check_dsp_bms_35kw check_dsp_bms_15kw check_dsp_bms_jbd check_dsp_bms_stm check_v02_jk check_v02_jbd check_v02_espnow
.PHONY: all run clean check_dsp_bms lora_socket_compat
