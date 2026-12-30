# Builds spud.3dsx with devkitPro. Normally run through ../build.sh
ifeq ($(strip $(DEVKITARM)),)
$(error DEVKITARM is not set. Use the devkitPro MSYS2 terminal)
endif

APP_TITLE       := Spud
APP_DESCRIPTION := Plays data converted from your own copy
APP_AUTHOR      := Personal build

TOPDIR ?= $(CURDIR)
include $(DEVKITARM)/3ds_rules

TARGET  := spud
BUILD   := build
SOURCES := source

ARCH     := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
CFLAGS   := -g -Wall -Wextra -O2 -mword-relocations -ffunction-sections $(ARCH) $(INCLUDE) -D__3DS__
LDFLAGS   = -specs=3dsx.specs -g $(ARCH) -Wl,-Map,$(notdir $*.map)
LIBS     := -lcitro2d -lcitro3d -lctru -lm

ifneq ($(BUILD),$(notdir $(CURDIR)))

export OUTPUT     := $(CURDIR)/$(TARGET)
export TOPDIR     := $(CURDIR)
export VPATH      := $(CURDIR)/$(SOURCES)
export DEPSDIR    := $(CURDIR)/$(BUILD)
export LD         := $(CC)
export OFILES     := $(patsubst %.c,%.o,$(notdir $(wildcard $(SOURCES)/*.c)))
export INCLUDE    := -I$(CURDIR)/$(SOURCES) -isystem $(CTRULIB)/include
export LIBPATHS   := -L$(CTRULIB)/lib
export _3DSXFLAGS += --smdh=$(OUTPUT).smdh

.PHONY: all clean
all:
	@mkdir -p $(BUILD)
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

clean:
	@rm -fr $(BUILD) $(TARGET).3dsx $(TARGET).smdh $(TARGET).elf

else

$(OUTPUT).3dsx: $(OUTPUT).elf $(OUTPUT).smdh
$(OUTPUT).elf: $(OFILES)

-include $(DEPSDIR)/*.d

endif
