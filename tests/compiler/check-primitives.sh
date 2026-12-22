#!/bin/sh
set -eu

zen=${1:?pass the Zen executable}
fixtures=$(dirname "$0")
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT

reject() {
    input="$fixtures/$1"
    diagnostic=$2
    shift 2
    emit=${1:-c}
    if [ "$#" -gt 0 ]; then shift; fi
    status=0
    "$zen" --emit="$emit" "$input" "$@" > "$scratch/output" 2> "$scratch/error" || status=$?
    if [ "$status" -ne 1 ] || [ -s "$scratch/output" ] ||
        ! grep -Fq -- "$diagnostic" "$scratch/error"; then
        printf 'Unexpected result for %s (exit %s)\n' "$input" "$status" >&2
        cat "$scratch/error" >&2
        exit 1
    fi
}

reject reject_slice_receiver.z 'slice() requires a named local Vec binding'
reject reject_slice_escape.z 'cannot return a slice that may borrow a local value'
reject reject_stored_local_slice.z 'a stored slice must borrow from a parameter or static bytes'
reject reject_saved_scoped_slice.z 'this scoped slice requires a direct Zen call argument'
reject reject_forwarded_scoped_slice.z 'this scoped slice requires a direct Zen call argument'
reject reject_integer_width.z 'integer literal does not fit u16'
reject reject_integer_overflow.z 'integer literal exceeds 64 bits'
reject reject_generic_arity.z 'generic argument count does not match the parameter list: middle<u8, u16>(1, 0x1234, true)'
reject reject_unicode_escape.z 'unsupported string escape: \é'
reject reject_optional_scope.z 'unknown name'
reject reject_discard_guard_payload.z 'owned value must be released or moved'
reject reject_variant_missing_arm.z 'expected two tagged match arms'
reject reject_immutable_rebind.z 'cannot rebind an immutable name'
reject reject_assignment_type.z 'operands must have the same type'
reject reject_loop_scope.z 'unknown name: byte'
reject reject_native_argument.z 'argument type does not match the parameter type'
reject reject_duplicate_ffi.z 'C binding name conflicts with another declaration'
reject reject_trait_signature.z 'function signature does not match the trait method'
reject reject_double_release.z 'use of a value after ownership was moved' c --interfaces "$fixtures/../../std"
reject reject_live_owner_overwrite.z 'cannot overwrite an owned value before releasing or moving it'
reject reject_loop_owner_move.z 'control flow changes which owned values are live'
reject reject_match_owner_selection.z 'control flow changes which owned values are live'
reject reject_moved_slice.z 'use of a value after ownership was moved' c --interfaces "$fixtures/../../std"
reject reject_overlapping_append.z 'mutable record borrow overlaps another borrow' c --interfaces "$fixtures/../../std"
reject reject_discard_growth.z 'owned value must be released or moved' c --interfaces "$fixtures/../../std"
reject reject_wildcard_owner.z 'owned value must be released or moved' c --interfaces "$fixtures/../../std"
reject reject_guard_owner.z 'owned value must be released or moved' c --interfaces "$fixtures/../../std"
reject reject_immutable_native_buffer.z 'MutSlice<u8> requires a named mutable byte Vec'
reject reject_mutual_records.z 'record field creates a by-value cycle: Left'
reject modules/reject_private.z 'imported module has no exported name: low_four'
reject modules/reject_duplicate.z 'duplicate imported name: mask'
reject modules/reject_unselected.z 'unknown function: extra'
reject modules/reject_unselected_record.z 'expected a supported scalar, slice, optional, or record type: Span'
reject modules/reject_duplicate_record.z 'duplicate imported name: Span'
reject modules/reject_private_interface.z 'public interface uses a type that is not exported: Private' zh

printf '%s\n' 'Bootstrap primitive rejection tests passed.'
