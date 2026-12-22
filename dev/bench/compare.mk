# Loaded after the project Makefile in the launcher's private directory.
ifneq ($(words $(wildcard previous tree-sitter.o)),2)
$(error run dev/benchmark-mac from the repository root)
endif

FORMAT ?= c
DRIVER ?= ./previous
suffix_c = c
suffix_mac-arm64 = s
suffix_mac-object = o
suffix = $(suffix_$(FORMAT))
host_objects = $(filter-out $(TREE_SITTER_OBJECT),$(MAC_HOST))

# Use single-file commands for the independent reference and the unbatched run.
define emit_files
set -eu; $(foreach module,$(ZEN_COMPILER_MODULES), \
    ./previous --target-os=$(ZEN_HOST_OS) --emit=$(1) $(call zen_source,$(module)) --interfaces $(ZEN_COMPILER_INTERFACES) \
        -o $(2)/zen-$(module)-self.$(suffix_$(1));) \
    ./previous --target-os=$(ZEN_HOST_OS) --emit=$(1) std/mem.z --interfaces $(ZEN_COMPILER_INTERFACES) -o $(2)/zen-std-mem.$(suffix_$(1))
endef

.PHONY: reference prepare inputs emit individual link verify
reference: build/zen zen-self-inputs
	mkdir -p cached/obj build/emitted reference/c reference/mac-arm64 reference/mac-object
	cp -Rp build/zen $(ZEN_COMPILER_INTERFACES) cached/
	cp -p $(host_objects) cached/obj/
	$(call emit_files,c,reference/c)
	$(call emit_files,mac-arm64,reference/mac-arm64)
	$(call emit_files,mac-object,reference/mac-object)

prepare:
	test -x cached/zen && test ! -e build/mac-arm64
	test "$(MODE)" = cached || test "$(MODE)" = full
	rm -rf build
	mkdir -p build/obj build/emitted build/linked
	cp -p cached/zen build/
	if test "$(MODE)" = cached; then cp -Rp cached/compiler-interfaces cached/obj build/; fi

# The driver passes -o build/zen to keep the extractor fixed.
inputs: zen-self-inputs

individual:
	$(call emit_files,c,build/emitted)

emit:
	$(call zen_batch,$(DRIVER),$(FORMAT),build/emitted,$(suffix))

obj_dir = $(if $(filter mac-object,$(FORMAT)),build/emitted,build/linked)
objects = $(addprefix $(obj_dir)/,$(notdir $(ZEN_RELINK_C:.c=.o)) zen-std-mem.o)
build/linked/%.o: build/emitted/%.$(suffix)
	clang -arch arm64 $(if $(filter c,$(FORMAT)),-I$(HOST) $(CFLAGS)) -c $< -o $@

link: $(objects)
	$(CC) -arch arm64 $^ $(MAC_HOST) -o build/child

verify:
	diff -r reference/$(FORMAT) build/emitted
	rm build/emitted/*.$(suffix)
