# Console build. Needs devkitPro with 3ds-dev, 3ds-curl, 3ds-libjpeg-turbo,
# 3ds-mbedtls and 3ds-zlib.
#   make       builds zalo3ds.3dsx for the Homebrew Launcher
#   make cia   also builds zalo3ds.cia for the HOME menu, see make-cia.sh
ifeq ($(strip $(DEVKITARM)),)
$(error Set DEVKITARM, for example: export DEVKITARM=/opt/devkitpro/devkitARM)
endif
include $(DEVKITARM)/3ds_rules

TARGET  := zalo3ds
OUT     := build/3ds
APP_TITLE       := Zalo 3DS
APP_DESCRIPTION := Unofficial Zalo client
APP_AUTHOR      := Homebrew

SRC  := $(wildcard core/*.cpp ui/*.cpp platform/3ds/*.cpp)
OBJ  := $(SRC:%.cpp=$(OUT)/%.o)
ARCH := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
CPPFLAGS := -D__3DS__ -I$(PORTLIBS)/include -I$(CTRULIB)/include
CXXFLAGS := -std=gnu++17 -O2 -g -Wall -ffunction-sections -fdata-sections -fno-exceptions -fno-rtti $(ARCH)
LDFLAGS  := -specs=3dsx.specs -g $(ARCH) -Wl,--gc-sections -Wl,-Map,$(OUT)/$(TARGET).map
LIBS := -L$(PORTLIBS)/lib -L$(CTRULIB)/lib -lcurl -ljpeg -lmbedtls -lmbedx509 -lmbedcrypto -lz -lcitro2d -lcitro3d -lctru -lm

.PHONY: all cia clean
all: $(TARGET).3dsx

cia: $(TARGET).cia
$(TARGET).cia: $(TARGET).3dsx platform/3ds/app.rsf platform/3ds/banner.bnr make-cia.sh
	sh make-cia.sh

$(TARGET).3dsx: $(OUT)/$(TARGET).elf $(OUT)/$(TARGET).smdh $(wildcard romfs/*)
	3dsxtool $< $@ --smdh=$(OUT)/$(TARGET).smdh --romfs=romfs
	@echo "Built $@"
$(OUT)/$(TARGET).smdh: icon.png
	@mkdir -p $(@D)
	smdhtool --create "$(APP_TITLE)" "$(APP_DESCRIPTION)" "$(APP_AUTHOR)" $< $@
$(OUT)/$(TARGET).elf: $(OBJ)
	$(CXX) $(LDFLAGS) $^ $(LIBS) -o $@
$(OUT)/%.o: %.cpp
	@mkdir -p $(@D)
	$(CXX) -MMD -MP $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@
clean:
	rm -rf build/3ds $(TARGET).3dsx $(TARGET).cia
-include $(OBJ:.o=.d)
