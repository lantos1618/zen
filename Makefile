CC ?= cc
CXX ?= c++
PKG_CONFIG ?= pkg-config
NM ?= nm
CFLAGS ?= -O2 -Wall -Wextra
CXXFLAGS ?= -O2 -Wall -Wextra

C11 = $(CC) $(CPPFLAGS) $(CFLAGS) -std=c11
CXX17 = $(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17
TREE_SITTER_CFLAGS = $(shell $(PKG_CONFIG) --cflags tree-sitter)
TREE_SITTER_LIBS = $(shell $(PKG_CONFIG) --libs tree-sitter)
BOOTSTRAP = src/bootstrap
BOOTSTRAP_TESTS = tests/bootstrap
EXAMPLES = dev/examples
IR_TO_C = experiments/ir-to-c
ZEN_COMPILER = src/compiler
ZEN_COMPILER_MODULES = syntax diagnostic storage index primitives type_syntax ast impls generics signature_table record_layouts imports \
                       signature_entries signature_types signature_records signature_imports signatures \
                       checked_body sema_expr sema ir_control ownership ir text_writer emit_c ir_write main
ZEN_COMPILER_INTERFACES = build/compiler-interfaces
ZEN_COMPILER_HEADERS = $(addprefix $(ZEN_COMPILER_INTERFACES)/,$(addsuffix .zh,$(ZEN_COMPILER_MODULES) mem))
ZEN_GENERATED_HEADERS = $(addprefix $(ZEN_COMPILER_INTERFACES)/,index.zh text_writer.zh signature_table.zh checked_body.zh ir_control.zh ir.zh emit_c.zh \
                                                         syntax.zh ast.zh signature_entries.zh sema_expr.zh impls.zh)
ZEN_AUTHORED_HEADERS = $(filter-out $(ZEN_GENERATED_HEADERS),$(ZEN_COMPILER_HEADERS))
ZEN_COMPILER_C = $(addprefix build/zen-compiler-,$(addsuffix .c,$(ZEN_COMPILER_MODULES)))
ZEN_COMPILER_OBJECTS = $(patsubst build/%.c,$(OBJ)/%.o,$(ZEN_COMPILER_C))
ZEN_ACCEPTANCE_MODULES = syntax diagnostic storage ast impls generics imports signature_table record_layouts signature_entries \
                         primitives type_syntax
zen_self_c = $(addprefix build/zen-,$(addsuffix -self.c,$(1)))
ZEN_ACCEPTANCE_MODULE_C = $(call zen_self_c,$(ZEN_ACCEPTANCE_MODULES))
ZEN_RELINKED_ACCEPTANCE_MODULE_C = $(addprefix build/relinked/,$(notdir $(ZEN_ACCEPTANCE_MODULE_C)))
ZEN_RELINK_C = $(call zen_self_c,$(ZEN_COMPILER_MODULES))
ZEN_RELINK_OBJECTS = $(patsubst build/%.c,$(OBJ)/%.o,$(ZEN_RELINK_C))
MODULES = $(BOOTSTRAP_TESTS)/modules
HOST = src/host
OBJ = build/obj
FRONTEND = $(wildcard $(BOOTSTRAP)/*.cpp)
HEADERS = $(wildcard $(BOOTSTRAP)/*.hpp) $(HOST)/tree_sitter_error.hpp

zen_acceptance_paths = $(addprefix build/,$(1)) $(addprefix build/relinked/,$(1))
zen_acceptance_compiler = ./build/$(if $(filter build/relinked/%,$@),zen-relinked,zen-compiler)
ZEN_ACCEPTANCE_PROGRAMS = zen-linear.c zen-return-guard.c \
                          zen-byte-loop.c zen-ffi-write.c zen-ir-ordered-calls.c zen-slice-access.c zen-usize-arithmetic.c \
                          zen-payload-variant.c zen-mutable-field.c zen-import-call.c
ZEN_ACCEPTANCE_PAIRED = zen-low-nibble.c zen-optional-word.c zen-span-record.c zen-record-layout.c zen-owned-block.c \
                       zen-std-bytes.c zen-std-mem.c zen-imported-allocator.c
ZEN_ACCEPTANCE_C = $(ZEN_ACCEPTANCE_PROGRAMS) $(ZEN_ACCEPTANCE_PAIRED)
ZEN_CONTROL_FLOW_C = zen-control-flow.c
ZEN_COMPILER_TEST_C = $(ZEN_ACCEPTANCE_C) $(ZEN_CONTROL_FLOW_C)
ZEN_ACCEPTANCE_BINS = $(call zen_acceptance_paths,check-zen-compiler)

build/zen: $(FRONTEND) $(HEADERS) $(OBJ)/parser.o | build
	$(CXX17) $(TREE_SITTER_CFLAGS) $(FRONTEND) $(OBJ)/parser.o $(LDFLAGS) $(TREE_SITTER_LIBS) -o $@

build build/relinked $(OBJ) $(ZEN_COMPILER_INTERFACES):
	mkdir -p $@

.PHONY: check-primitives check-host-file check-host-buffer check-host-writer \
        check-host-parse check-package-link check-numbers check-zen-compiler \
        check-byte-writer check-airlock check-mailbox check-zen-self-build check-interface-discovery check-zen-ir check-zen-control-flow

check-zen-self-build: build/relinked/zen-ffi-write.c build/zen-ffi-write.c
	cmp $^
	@set -eu; generated=$$(mktemp build/zen-fixed-point.XXXXXX); \
	    trap 'rm -f -- "$$generated"' EXIT; \
	    for module in $(ZEN_COMPILER_MODULES); do \
	        ./build/zen-relinked --emit=c "$(ZEN_COMPILER)/$$module.z" --interfaces $(ZEN_COMPILER_INTERFACES) > "$$generated"; \
	        cmp "build/zen-$$module-self.c" "$$generated"; \
	    done; \
	    ./build/zen-relinked --emit=c std/mem.z > "$$generated"; \
	    cmp build/zen-std-mem.c "$$generated"

check-interface-discovery: build/zen build/zen-compiler build/zen-relinked
	CC="$(CC)" sh $(BOOTSTRAP_TESTS)/check-interface-discovery.sh $^
	sh $(BOOTSTRAP_TESTS)/check-adjacent-header.sh $^

check-zen-ir: build/zen-compiler build/zen-relinked
	node $(BOOTSTRAP_TESTS)/check-zen-ir.js ./build/zen-compiler ./build/zen-relinked

check-zen-control-flow: $(call zen_acceptance_paths,$(ZEN_CONTROL_FLOW_C)) \
                        $(BOOTSTRAP_TESTS)/check-zen-control-flow.c $(OBJ)/zen-host-file.o
	@set -eu; output=$$(mktemp -d build/zen-control-flow-check.XXXXXX); \
	    trap 'rm -rf -- "$$output"' EXIT; \
	    for source in $(call zen_acceptance_paths,$(ZEN_CONTROL_FLOW_C)); do \
	        case "$$source" in build/relinked/*) compiler=./build/zen-relinked ;; *) compiler=./build/zen-compiler ;; esac; \
	        "$$compiler" --emit=ir $(BOOTSTRAP_TESTS)/zen_control_flow.z -o "$$output/control.ir"; \
	        for level in -O0 -O2; do \
	            printf 'Checking C and interpreted IR in %s (%s)\n' "$$source" "$$level"; \
	            $(C11) "$$level" -Werror -I$(HOST) "$$source" $(BOOTSTRAP_TESTS)/check-zen-control-flow.c \
	                $(OBJ)/zen-host-file.o $(LDFLAGS) -o "$$output/check"; \
	            "$$output/check" > "$$output/results"; \
	            node $(BOOTSTRAP_TESTS)/check-zen-control-flow.js "$$output/control.ir" "$$output/results"; \
	        done; \
	    done

check-zen-compiler: $(ZEN_ACCEPTANCE_BINS) check-zen-control-flow
	sh $(BOOTSTRAP_TESTS)/check-output-limits.sh ./build/zen-compiler ./build/zen-relinked
	@set -eu; output=$$(mktemp -d build/zen-compiler-check.XXXXXX); \
	    trap 'rm -rf "$$output"' EXIT; \
	    ulimit -c 0; \
	    reject() { \
	        input=$$1; diagnostic=$$2; shift 2; \
	        status=0; "$$compiler" "$$@" < "$(BOOTSTRAP_TESTS)/$$input" \
	            > "$$output/generated.c" 2> "$$output/error" || status=$$?; \
	        test "$$status" -eq 1; test ! -s "$$output/generated.c"; \
	        grep -Fx "$$diagnostic" "$$output/error"; \
	    }; \
	    for harness in $(ZEN_ACCEPTANCE_BINS); do \
	        directory=$${harness%/*}; \
	        compiler=./build/zen-compiler; \
	        if [ "$$directory" = build/relinked ]; then compiler=./build/zen-relinked; fi; \
	        printf 'Checking %s\n' "$$compiler"; \
	        sh $(BOOTSTRAP_TESTS)/check-layout-cycle.sh "$$compiler"; \
	        "./$$harness"; \
	        reject reject_forward_arity.z '26-28: wrong number of arguments'; \
	        reject reject_missing_return_type.z '0-19: expected a return type'; \
	        reject reject_forward_local.z '26-32: unknown name'; \
	        reject reject_assignment_type.z '75-80: expected usize'; \
	        reject reject_byte_loop_scope.z '82-88: unknown name'; \
	        reject reject_match_arm_scope.z '128-135: unknown name'; \
	        reject reject_ffi_slice_argument.z '177-178: expected Slice<u8>'; \
	        reject reject_native_symbol_collision.z '92-105: generated C symbol is already used'; \
	        reject reject_record_field.z '72-78: unknown record field'; \
	        reject reject_recursive_layout.z '0-4: record has a recursive by-value layout'; \
	        reject reject_block_use_after_move.z '106-111: use of a value after ownership was moved'; \
	        reject reject_live_owner_overwrite.z '146-157: assignment would overwrite a live owner'; \
	        reject reject_loop_owner_move.z '166-180: ownership cannot change across this control-flow path'; \
	        reject reject_match_owner_selection.z '187-248: ownership cannot change across this control-flow path'; \
	        reject reject_block_borrow_and_move.z '144-149: use of a value after ownership was moved'; \
	        reject reject_optional_owner_move.z '105-111: use of a value after ownership was moved'; \
	        reject reject_owned_result_ok.z '110-115: owned storage must be returned or released'; \
	        reject reject_owned_result_err.z '141-146: owned storage must be returned or released'; \
	        reject reject_cst_escape.z '464-481: use this borrowed byte view directly'; \
	        reject reject_cst_replace.z '125-131: cannot replace a record with borrowed byte fields through a pointer'; \
	        reject reject_constant_overflow.z '29-34: expected an integer literal that fits the declared u8, u16, or usize type'; \
	        reject modules/reject_private.z '1-9: interface has no exported declaration with this name' --interfaces build; \
	        reject modules/reject_unselected.z '33-38: unknown function' --interfaces build; \
	    done

build/check-zen-compiler: $(addprefix build/,$(ZEN_ACCEPTANCE_C)) $(ZEN_ACCEPTANCE_MODULE_C)
build/relinked/check-zen-compiler: $(addprefix build/relinked/,$(ZEN_ACCEPTANCE_C)) $(ZEN_RELINKED_ACCEPTANCE_MODULE_C)
$(ZEN_ACCEPTANCE_BINS): build/zen-import-masks.c $(BOOTSTRAP_TESTS)/check-zen-compiler.c \
                       $(OBJ)/zen-host-file.o $(OBJ)/zen-host-memory.o
	$(C11) -Werror -I$(HOST) $^ $(LDFLAGS) -o $@

$(call zen_acceptance_paths,zen-linear.c): $(BOOTSTRAP_TESTS)/zen_linear.z
$(call zen_acceptance_paths,zen-low-nibble.c): $(MODULES)/low_nibble.z $(MODULES)/low_nibble.zh
$(call zen_acceptance_paths,zen-return-guard.c): $(BOOTSTRAP_TESTS)/zen_guarded_byte_equals.z
$(call zen_acceptance_paths,zen-byte-loop.c): $(BOOTSTRAP_TESTS)/zen_byte_loop.z
$(call zen_acceptance_paths,zen-ffi-write.c): $(BOOTSTRAP_TESTS)/zen_ffi_write.z
$(call zen_acceptance_paths,zen-ir-ordered-calls.c): $(BOOTSTRAP_TESTS)/zen_ir_ordered_calls.z
$(call zen_acceptance_paths,$(ZEN_CONTROL_FLOW_C)): $(BOOTSTRAP_TESTS)/zen_control_flow.z
$(call zen_acceptance_paths,zen-slice-access.c): $(BOOTSTRAP_TESTS)/zen_slice_access.z
$(call zen_acceptance_paths,zen-usize-arithmetic.c): $(BOOTSTRAP_TESTS)/zen_usize_arithmetic.z
$(call zen_acceptance_paths,zen-payload-variant.c): $(BOOTSTRAP_TESTS)/zen_payload_variant.z
$(call zen_acceptance_paths,zen-mutable-field.c): $(BOOTSTRAP_TESTS)/zen_mutable_field.z
$(call zen_acceptance_paths,zen-import-call.c): $(MODULES)/caller.z build/masks.zh
$(call zen_acceptance_paths,zen-imported-allocator.c): $(BOOTSTRAP_TESTS)/zen_imported_allocator.z $(BOOTSTRAP_TESTS)/zen_imported_allocator.zh std/mem.zh
$(call zen_acceptance_paths,zen-optional-word.c): $(MODULES)/optional_word.z $(MODULES)/optional_word.zh
$(call zen_acceptance_paths,zen-span-record.c): $(BOOTSTRAP_TESTS)/zen_span_record.z $(BOOTSTRAP_TESTS)/zen_span_record.zh
$(call zen_acceptance_paths,zen-record-layout.c): $(BOOTSTRAP_TESTS)/zen_record_layout.z $(BOOTSTRAP_TESTS)/zen_record_layout.zh
$(call zen_acceptance_paths,zen-owned-block.c): $(BOOTSTRAP_TESTS)/zen_owned_block.z $(BOOTSTRAP_TESTS)/zen_owned_block.zh
$(call zen_acceptance_paths,zen-std-bytes.c): std/bytes.z std/bytes.zh
$(call zen_acceptance_paths,zen-std-mem.c): std/mem.z std/mem.zh
$(ZEN_RELINK_C): build/zen-%-self.c: $(ZEN_COMPILER)/%.z $(ZEN_COMPILER_HEADERS) build/zen-compiler
$(ZEN_RELINKED_ACCEPTANCE_MODULE_C): build/relinked/zen-%-self.c: $(ZEN_COMPILER)/%.z $(ZEN_COMPILER_HEADERS) build/zen-relinked | build/relinked
$(ZEN_RELINK_C) $(ZEN_RELINKED_ACCEPTANCE_MODULE_C):
	$(zen_acceptance_compiler) --emit=c $< --interfaces $(ZEN_COMPILER_INTERFACES) > $@.tmp
	mv $@.tmp $@

zen_entry_source = $(firstword $(filter %.z,$^))

$(addprefix build/,$(ZEN_COMPILER_TEST_C)): build/zen-compiler
$(addprefix build/relinked/,$(ZEN_COMPILER_TEST_C)): build/zen-relinked | build/relinked
$(call zen_acceptance_paths,zen-import-call.c): acceptance_interfaces = build
$(call zen_acceptance_paths,zen-imported-allocator.c): acceptance_interfaces = std
$(call zen_acceptance_paths,$(ZEN_COMPILER_TEST_C)):
	$(zen_acceptance_compiler) --emit=c $(zen_entry_source) $(if $(acceptance_interfaces),--interfaces $(acceptance_interfaces)) -o $@

$(ZEN_COMPILER_INTERFACES)/mem.zh: std/mem.zh
$(filter-out $(ZEN_COMPILER_INTERFACES)/mem.zh,$(ZEN_AUTHORED_HEADERS)): \
    $(ZEN_COMPILER_INTERFACES)/%.zh: $(ZEN_COMPILER)/%.zh
$(ZEN_AUTHORED_HEADERS): | $(ZEN_COMPILER_INTERFACES)
	cp $< $@

$(filter-out $(ZEN_COMPILER_INTERFACES)/syntax.zh,$(ZEN_GENERATED_HEADERS)): $(ZEN_COMPILER_INTERFACES)/syntax.zh
$(addprefix $(ZEN_COMPILER_INTERFACES)/,ast.zh signature_table.zh): $(ZEN_COMPILER_INTERFACES)/impls.zh
$(ZEN_COMPILER_INTERFACES)/signature_entries.zh: $(ZEN_COMPILER_INTERFACES)/signature_table.zh
$(ZEN_COMPILER_INTERFACES)/checked_body.zh: $(ZEN_COMPILER_INTERFACES)/signature_table.zh
$(ZEN_COMPILER_INTERFACES)/sema_expr.zh: $(ZEN_COMPILER_INTERFACES)/checked_body.zh $(ZEN_COMPILER_INTERFACES)/signature_entries.zh
$(ZEN_COMPILER_INTERFACES)/ir_control.zh: $(ZEN_COMPILER_INTERFACES)/checked_body.zh $(ZEN_COMPILER_INTERFACES)/index.zh
$(ZEN_COMPILER_INTERFACES)/ir.zh: $(ZEN_COMPILER_INTERFACES)/ir_control.zh
$(ZEN_COMPILER_INTERFACES)/emit_c.zh: $(ZEN_COMPILER_INTERFACES)/ir.zh $(ZEN_COMPILER_INTERFACES)/text_writer.zh $(ZEN_COMPILER_INTERFACES)/signature_entries.zh
$(ZEN_GENERATED_HEADERS): $(ZEN_COMPILER_INTERFACES)/%.zh: $(ZEN_COMPILER)/%.z $(ZEN_AUTHORED_HEADERS) build/zen | $(ZEN_COMPILER_INTERFACES)
	./build/zen --emit=zh $< --interfaces $(ZEN_COMPILER_INTERFACES) -o $@.tmp
	mv $@.tmp $@

$(ZEN_COMPILER_C): build/zen-compiler-%.c: $(ZEN_COMPILER)/%.z $(ZEN_COMPILER_HEADERS)
$(ZEN_COMPILER_C): seed_interfaces = $(ZEN_COMPILER_INTERFACES)

check-byte-writer: build/check-byte-writer

build/byte-writer.c: experiments/byte-writer/writer.z std/mem.zh

build/check-byte-writer: experiments/byte-writer/check.c $(HOST)/zen_host_writer.c $(OBJ)/mem.o \
                         $(OBJ)/zen-host-memory.o $(HOST)/zen_host_writer.h build/byte-writer.c
	$(C11) -Werror -I$(HOST) -Ibuild $(filter-out %.h build/byte-writer.c,$^) $(LDFLAGS) -o $@

check-airlock: build/check-airlock

build/check-airlock: experiments/airlock/airlock.cpp | build
	$(CXX17) -Werror $< $(LDFLAGS) -o $@

check-mailbox: build/check-mailbox
	./$<

build/check-mailbox: experiments/packet-mailbox/cpp_packet_mailbox.cpp experiments/packet-mailbox/cpp_packet_mailbox.hpp \
                     src/runtime/mailbox.hpp | build
	$(CXX17) -Werror -pthread $< $(LDFLAGS) -o $@

check-primitives: build/check-primitives build/spans.zh
	./build/check-primitives
	sh $(BOOTSTRAP_TESTS)/check-primitives.sh ./build/zen
	cmp $(MODULES)/spans.expected.zh build/spans.zh

check-numbers: build/numbers.c $(BOOTSTRAP_TESTS)/check-numbers.c
	@set -eu; ulimit -c 0; \
	    for opt in O0 O2; do \
	        $(C11) -$$opt -Werror $^ $(LDFLAGS) -o build/check-numbers-$$opt; \
	        ./build/check-numbers-$$opt; \
	    done

check-host-file: build/check-host-file
check-byte-writer check-airlock check-host-file:
	./$<

check-host-buffer: build/zen
	CC="$(CC)" CXX="$(CXX)" AR="$(AR)" ./build/zen test std/Package.z \
	    -- $(CPPFLAGS) $(CFLAGS) -- $(LDFLAGS) -- $(CPPFLAGS) $(CXXFLAGS)

check-host-writer: build/check-written-mask
	./build/check-written-mask
	sh $(BOOTSTRAP_TESTS)/check-writer-masks.sh ./build/emit-mask $(EXAMPLES)/zen_tag_flags.z \
	    $(BOOTSTRAP_TESTS)/reject_mask_u8.z $(BOOTSTRAP_TESTS)/zen_byte_equals.z \
	    $(BOOTSTRAP_TESTS)/zen_guarded_byte_equals.z $(BOOTSTRAP_TESTS)/tag_flags_equivalent.z

check-host-parse: build/check-host-parse
	node $(BOOTSTRAP_TESTS)/check-cst-wire.js
	./$< $(EXAMPLES)/zen_tag_flags.z

check-package-link: build/zen
	@set -eu; output=$$(mktemp -d build/package-check.XXXXXX); \
	    trap 'rm -rf "$$output"' EXIT; \
	    CC="$(CC)" AR="$(AR)" ./$< test $(BOOTSTRAP_TESTS)/Package.z -o "$$output" -- $(CPPFLAGS) $(CFLAGS) -- $(LDFLAGS); \
	    $(NM) -u "$$output"/zen-package.*/obj/check_spans.o | grep -Eq '[[:space:]]_?zen_make_span$$'; \
	    starter=$$(CC="$(CC)" CXX="$(CXX)" AR="$(AR)" ./$< build zen-starter/Package.z -o "$$output" \
	        -- $(CPPFLAGS) $(CFLAGS) -- $(LDFLAGS) -- $(CPPFLAGS) $(CXXFLAGS)); \
	    "$$starter/targets/triage/triage" > "$$output/triage.out"; \
	    printf '%s\n' 'Queue for support' | cmp - "$$output/triage.out"; \
	    $(NM) -u "$$starter/obj/triage.o" | grep -Eq '[[:space:]]_?zen_triage_ticket$$'

build/check-primitives: build/primitives.c build/bytes.c build/expr-len.c build/byte-check.c build/count-byte.c \
                        build/name-start.c build/import-call.c $(BOOTSTRAP_TESTS)/check-primitives.c
WRITTEN_C = build/zen-written-mask.c build/zen-written-equality.c \
            build/zen-written-less-zero.c build/zen-written-guard.c
build/check-written-mask: $(WRITTEN_C) $(BOOTSTRAP_TESTS)/check-written-mask.c

build/check-primitives build/check-written-mask:
	$(C11) $^ $(LDFLAGS) -o $@

build/check-host-file: $(OBJ)/count-file-byte.o $(OBJ)/scoped-borrow.o $(OBJ)/check-host-file.o $(OBJ)/zen-host-file.o
ZEN_HOST_OBJECTS = $(addprefix $(OBJ)/, zen-host-memory.o zen-host-file.o zen-host-parse.o parser.o)
ZEN_RUNTIME_OBJECTS = $(OBJ)/mem.o $(ZEN_HOST_OBJECTS)
build/emit-mask: $(OBJ)/compile-u8-binary.o $(OBJ)/ir-to-c-u8-binary.o $(OBJ)/emit-mask.o $(ZEN_RUNTIME_OBJECTS)
build/zen-compiler: $(OBJ)/zen-compiler-entry.o $(ZEN_COMPILER_OBJECTS) $(ZEN_RUNTIME_OBJECTS)
build/zen-relinked: $(OBJ)/zen-compiler-entry.o $(ZEN_RELINK_OBJECTS) $(OBJ)/zen-std-mem.o $(ZEN_HOST_OBJECTS)

build/check-host-file:
	$(CXX) $(LDFLAGS) $^ -o $@

build/check-host-parse: $(OBJ)/parse-file.o $(OBJ)/check-host-parse.o $(OBJ)/zen-host-file.o $(OBJ)/zen-host-parse.o $(OBJ)/parser.o
build/check-host-parse build/emit-mask build/zen-compiler build/zen-relinked:
	$(CXX) $(LDFLAGS) $^ $(TREE_SITTER_LIBS) -o $@

# List the entry source before its Zen dependencies.
build/expr-len.c: $(EXAMPLES)/zen_expr_len.z
build/byte-check.c: $(EXAMPLES)/zen_byte_check.z
build/count-byte.c: $(EXAMPLES)/zen_count_byte.z
build/name-start.c: $(BOOTSTRAP_TESTS)/zen_nested_record.z
build/import-call.c: $(MODULES)/caller.z $(MODULES)/masks.z
build/scoped-borrow.c: $(BOOTSTRAP_TESTS)/zen_scoped_borrow.z
build/parse-file.c: $(BOOTSTRAP_TESTS)/zen_parse_file.z
build/numbers.c: $(BOOTSTRAP_TESTS)/numbers.z
build/zen-import-masks.c: $(MODULES)/masks.z

build/bytes.c build/mem.c: build/%.c: std/%.z std/%.zh
build/count-file-byte.c: $(EXAMPLES)/zen_count_file_byte.z $(EXAMPLES)/zen_count_file_byte.zh
build/primitives.c: $(BOOTSTRAP_TESTS)/zen_primitives.z std/bytes.zh
build/ir-to-c-u8-binary.c: $(IR_TO_C)/u8_binary.z $(IR_TO_C)/u8_binary.zh std/mem.zh
build/compile-u8-binary.c: $(IR_TO_C)/compile_u8_binary.z $(IR_TO_C)/compile_u8_binary.zh $(IR_TO_C)/u8_binary.zh
build/byte-writer.c build/primitives.c build/ir-to-c-u8-binary.c: seed_interfaces = std
build/compile-u8-binary.c: seed_interfaces = $(IR_TO_C)

SEED_C = $(addprefix build/, expr-len.c byte-check.c count-byte.c name-start.c \
                            import-call.c scoped-borrow.c parse-file.c numbers.c zen-import-masks.c bytes.c mem.c \
                            count-file-byte.c primitives.c byte-writer.c ir-to-c-u8-binary.c compile-u8-binary.c)
$(SEED_C) $(ZEN_COMPILER_C): build/zen
	./build/zen --emit=c $(zen_entry_source) $(if $(seed_interfaces),--interfaces $(seed_interfaces)) -o $@

build/zen-written-mask.c: $(EXAMPLES)/zen_tag_flags.z
build/zen-written-equality.c: $(BOOTSTRAP_TESTS)/zen_byte_equals.z
build/zen-written-less-zero.c: $(BOOTSTRAP_TESTS)/byte_less_zero.z
build/zen-written-guard.c: $(BOOTSTRAP_TESTS)/zen_guarded_byte_equals.z

$(WRITTEN_C): build/emit-mask
	./build/emit-mask < $(zen_entry_source) > $@.tmp
	mv $@.tmp $@

build/masks.zh: $(MODULES)/masks.z
build/spans.zh: $(MODULES)/spans.z
build/masks.zh build/spans.zh: build/zen
	./build/zen --emit=zh $(zen_entry_source) -o $@

C_GENERATED_OBJECTS = $(addprefix $(OBJ)/,count-file-byte.o scoped-borrow.o ir-to-c-u8-binary.o mem.o \
                                        parse-file.o compile-u8-binary.o zen-std-mem.o) \
                      $(ZEN_COMPILER_OBJECTS) $(ZEN_RELINK_OBJECTS)
C_CHECK_OBJECTS = $(addprefix $(OBJ)/,check-host-file.o check-host-parse.o emit-mask.o)
C_OBJECTS = $(C_GENERATED_OBJECTS) $(C_CHECK_OBJECTS) $(OBJ)/parser.o $(OBJ)/zen-compiler-entry.o

$(OBJ)/parser.o: src/parser.c
$(OBJ)/zen-compiler-entry.o: $(ZEN_COMPILER)/main.c
$(C_GENERATED_OBJECTS): $(OBJ)/%.o: build/%.c
$(C_CHECK_OBJECTS): $(OBJ)/%.o: $(BOOTSTRAP_TESTS)/%.c
$(C_OBJECTS): Makefile | $(OBJ)
	$(C11) -I$(HOST) -MMD -MP -c $(firstword $(filter %.c,$^)) -o $@

$(OBJ)/zen-host-parse.o: host_cflags = $(TREE_SITTER_CFLAGS)
$(OBJ)/zen-host-parse.o: $(HOST)/tree_sitter_error.hpp
$(addprefix $(OBJ)/zen-host-,file.o memory.o parse.o): $(OBJ)/zen-host-%.o: $(HOST)/zen_host_%.cpp $(HOST)/zen_host_%.h | $(OBJ)
	$(CXX17) $(host_cflags) -c $< -o $@

-include $(C_OBJECTS:.o=.d)
