# Root Makefile for PrismQuanta (Linux & Windows)

ifeq ($(OS),Windows_NT)
    MAKE_CMD := $(MAKE)
    RM_RF = @if exist "$(subst /,\,$(1))" rmdir /S /Q "$(subst /,\,$(1))"
    RM_F  = @if exist "$(subst /,\,$(1))" del /F /Q "$(subst /,\,$(1))"
else
    MAKE_CMD := $(MAKE)
    RM_RF = @rm -rf "$(1)"
    RM_F  = @rm -f "$(1)"
endif

.PHONY: all installer interface test sdd clean clean-artifacts distclean

all: installer interface

installer:
	$(MAKE_CMD) -C installer all

interface:
	$(MAKE_CMD) -C interface all

test:
	$(MAKE_CMD) -C installer test
	$(MAKE_CMD) -C interface test

sdd:
	$(MAKE_CMD) -C installer sdd

clean:
	$(call RM_RF,installer/build)
	$(call RM_RF,interface/build)

clean-artifacts: clean
	$(call RM_F,logs/interface.log)
	$(call RM_F,logs/.timeout)
	$(call RM_F,memory/current_prompt.txt)
	$(call RM_F,memory/current_response.txt)
	$(call RM_F,state.json)

distclean: clean-artifacts
