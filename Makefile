O_FLAGS := -O0 -g3 -gcodeview -fno-omit-frame-pointer -fsanitize-trap=undefined,nullability
Wl_FLAGS := -Wl,--pdb=beryl.pdb

ifeq ($(RELEASE), true)
	O_FLAGS := -Os
	Wl_FLAGS :=
endif

C_FLAGS := -Wall -Wextra -Wconversion -Wno-sign-conversion -Wno-multichar \
  $(O_FLAGS) -march=native -nostdlib -fno-builtin \
  -fno-strict-aliasing -fstrict-flex-arrays=3 -fblocks \
  -fno-asynchronous-unwind-tables -fno-omit-frame-pointer \
  -fmacro-backtrace-limit=1 \
  $(CFLAGS)

LINK_FLAGS := -mwindows -mno-stack-arg-probe -Xlinker --stack=0x200000,0x200000 \
  -Wl,--gc-sections -fuse-ld=lld $(Wl_FLAGS) -Wl,-subsystem,console

LIBS := -lkernel32

# for disassembly in emacs https://github.com/jart/disaster
%.o: %.c
	clang $(C_FLAGS) -g3 -gdwarf-5 -o $@ -c $<

# for the test suite
%.dll: %.c
	clang $(C_FLAGS) $(LINK_FLAGS) -shared -o $@ $< -DTEST $(LIBS) $(LDFLAGS)

.PHONY: test
test: beryl.dll
	../test/luajit.exe test/sanity.lua

%:
	clang $(C_FLAGS) $(LINK_FLAGS) -o $@.exe $@.c $(LIBS) $(LDFLAGS)
