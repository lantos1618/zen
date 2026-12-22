#include "diagnostic.hpp"

#include "primitives.hpp"

#include <cstddef>
#include <iterator>
#include <ostream>
#include <stdexcept>
#include <string>

namespace zen {
namespace {

constexpr std::string_view message_separator = ": ";
constexpr std::string_view line_breaks = "\r\n";
constexpr char quoted_path[] = " '";
constexpr char unknown_internal_error[] = "unknown internal error code";

template <typename Code>
struct Message {
    Code code;
    const char* text;
};

constexpr Message<DiagnosticCode> source_messages[] = {
    {DiagnosticCode::InvalidSyntax, "invalid Zen syntax"},
    {DiagnosticCode::SourceTooLarge, "source is too large for Tree-sitter"},
    {DiagnosticCode::ExpectedIdentifier, "expected an identifier"},
    {DiagnosticCode::ExpectedFunctionOrConstant, "expected at least one function or constant declaration"},
    {DiagnosticCode::ExpectedModulePath, "expected @pkg.local.name, @pkg.remote.name or @pkg.std.name"},
    {DiagnosticCode::ExpectedTargetMatch, "expected a target.os match with {target} = @pkg.builtin"},
    {DiagnosticCode::UnknownTargetOs, "unknown target OS pattern"},
    {DiagnosticCode::MissingTargetOs, "no matching arm for the target OS"},
    {DiagnosticCode::ShadowedBuiltin, "name conflicts with a builtin import"},
    {DiagnosticCode::InvalidModuleFunction, "expected a private zero-argument function returning Module"},
    {DiagnosticCode::ModuleCycle, "cycle in compile-time module selection"},
    {DiagnosticCode::DuplicateImportedModule, "module already imported"},
    {DiagnosticCode::UnsupportedImportReexport, "bootstrap imports cannot re-export a name"},
    {DiagnosticCode::ImportSelf, "module cannot import itself"},
    {DiagnosticCode::ImportCycle, "cyclic interface import"},
    {DiagnosticCode::UnsupportedImportedModule, "standalone sibling sources can only import @pkg.std modules"},
    {DiagnosticCode::UnknownImportedName, "imported module has no exported name"},
    {DiagnosticCode::DuplicateImportedName, "duplicate imported name"},
    {DiagnosticCode::PrivateInterfaceType, "public interface uses a type that is not exported"},
    {DiagnosticCode::ExpectedPlainFunction, "expected a plain function declaration"},
    {DiagnosticCode::ExpectedInterfaceSignature, "expected an exported function signature"},
    {DiagnosticCode::UnsupportedImportedInterface, "bootstrap interface imports cannot declare native bindings"},
    {DiagnosticCode::HeaderMismatch, "header declarations differ from the implementation's exports"},
    {DiagnosticCode::MissingFunctionBody, "public function is missing an implementation"},
    {DiagnosticCode::InterfaceParameterMismatch, "implementation parameters must match the public signature"},
    {DiagnosticCode::InterfaceResultMismatch, "implementation return type must match the public signature"},
    {DiagnosticCode::ExpectedPlainRecord, "expected a plain record declaration"},
    {DiagnosticCode::ExpectedPlainRecordField, "expected a plain record field with a type"},
    {DiagnosticCode::ExpectedRecordFields, "record needs at least one field"},
    {DiagnosticCode::UnsupportedRecordFieldType, "unsupported bootstrap record field type"},
    {DiagnosticCode::RecursiveRecordField, "record field creates a by-value cycle"},
    {DiagnosticCode::DuplicateRecord, "record name conflicts with another declaration or type"},
    {DiagnosticCode::DuplicateRecordField, "duplicate record field"},
    {DiagnosticCode::ExpectedTraitSignature, "expected a trait method signature"},
    {DiagnosticCode::InvalidTraitParameter, "expected one unbounded receiver type parameter, e.g. Trait<T>"},
    {DiagnosticCode::UnsupportedTraitType, "unsupported type in trait method signature"},
    {DiagnosticCode::ExpectedImpl, "expected .impl for a trait implementation"},
    {DiagnosticCode::ExpectedMethodBinding, "expected method = function in a trait implementation"},
    {DiagnosticCode::ExpectedImplSignature, "expected a starred method signature in a module header"},
    {DiagnosticCode::DuplicateTrait, "trait name conflicts with another declaration or type"},
    {DiagnosticCode::DuplicateTraitMethod, "method already declared or implemented"},
    {DiagnosticCode::InvalidImplTarget, "trait implementation requires a visible record type"},
    {DiagnosticCode::PrimitiveImplRequiresLocalTrait, "primitive implementation requires a trait declared in this module"},
    {DiagnosticCode::UnknownTrait, "unknown trait"},
    {DiagnosticCode::UnsatisfiedTraitBound, "type argument does not implement the required trait"},
    {DiagnosticCode::UnexpectedTraitMethod, "method does not belong to this trait"},
    {DiagnosticCode::MissingTraitMethod, "implementation is missing a required trait method"},
    {DiagnosticCode::TraitSignatureMismatch, "function signature does not match the trait method"},
    {DiagnosticCode::RecordFieldCountMismatch, "record constructor needs every field"},
    {DiagnosticCode::ExpectedNamedField, "record constructor arguments must name their fields"},
    {DiagnosticCode::UnknownRecordField, "unknown record field"},
    {DiagnosticCode::PrivateRecordField, "record field is private"},
    {DiagnosticCode::InvalidOwnedField, "an owning field must be private"},
    {DiagnosticCode::InvalidMutableReceiver, "a mutable receiver requires a named mutable record and writable fields"},
    {DiagnosticCode::InvalidSharedReceiver, "a read-only receiver requires a named record"},
    {DiagnosticCode::InvalidMethodReceiver, "method must take its record or a pointer to it first"},
    {DiagnosticCode::ExpectedWritableRecord, "replace requires a writable record borrow"},
    {DiagnosticCode::ConflictingRecordBorrow, "mutable record borrow overlaps another borrow"},
    {DiagnosticCode::OverwriteLiveOwner, "cannot overwrite an owned value before releasing or moving it"},
    {DiagnosticCode::MoveThroughBorrow, "cannot move an owning field through a borrowed record"},
    {DiagnosticCode::ExpectedBorrowedPointer,
        "expected an optional owning pointer field reached through a read-only receiver"},
    {DiagnosticCode::ExpectedOwnedByteStorage, "expected Res<OwnedPtr<u8>> for the destination"},
    {DiagnosticCode::InvalidNativeSliceSignature,
        "a C slice result requires one Res<Ptr<u8>> parameter and may take additional scalars"},
    {DiagnosticCode::UseAfterMove, "use of a value after ownership was moved"},
    {DiagnosticCode::UnreleasedOwner, "owned value must be released or moved"},
    {DiagnosticCode::InconsistentOwnership, "control flow changes which owned values are live"},
    {DiagnosticCode::ExpectedRecordReceiver, "field access requires a record"},
    {DiagnosticCode::ExpectedPlainVariant, "expected a plain tagged variant declaration"},
    {DiagnosticCode::ExpectedVariantCases, "expected at least two variant cases"},
    {DiagnosticCode::UnsupportedVariantPayload, "variant payload must be a scalar or record"},
    {DiagnosticCode::DuplicateVariantType, "variant name conflicts with another declaration or type"},
    {DiagnosticCode::DuplicateVariantTag, "duplicate variant tag"},
    {DiagnosticCode::UnknownVariantTag, "tag does not match the constructor or pattern for this type"},
    {DiagnosticCode::ExpectedConstantGroup, "expected a constant group"},
    {DiagnosticCode::ExpectedStringConstant, "expected an immutable string constant"},
    {DiagnosticCode::ExpectedConstantLiteral, "expected a string literal or a typed integer literal"},
    {DiagnosticCode::ExpectedConstantIntegerType, "expected an integer type for this constant"},
    {DiagnosticCode::DuplicateConstant, "duplicate constant"},
    {DiagnosticCode::DuplicateConstantMember, "duplicate constant group member"},
    {DiagnosticCode::UnknownConstantMember, "unknown constant group member"},
    {DiagnosticCode::ExpectedForeignSignature, "expected a private, non-generic foreign signature"},
    {DiagnosticCode::UnknownForeignDeclaration, "ffi requires an inline or header signature"},
    {DiagnosticCode::ExpectedForeignExpression, "expected an ffi expression for this declaration"},
    {DiagnosticCode::UnsupportedForeignSignature, "unsupported native function signature"},
    {DiagnosticCode::UnsupportedForeignAdapter, "unsupported ffi adapter for this output"},
    {DiagnosticCode::InvalidNativeHeader, "expected a C header path without escapes"},
    {DiagnosticCode::InvalidNativeSymbol, "expected a C identifier in the symbol string"},
    {DiagnosticCode::ExpectedScalarNativeType, "C import result must be scalar, unit, Res<OwnedPtr<u8>>, or Slice<u8>"},
    {DiagnosticCode::ExpectedNativeParameter,
        "C import parameter must be scalar, a byte slice, or a supported byte pointer"},
    {DiagnosticCode::ExpectedMutableByteBuffer, "MutSlice<u8> requires a named mutable byte Vec"},
    {DiagnosticCode::DuplicateNativeBinding, "C binding name conflicts with another declaration"},
    {DiagnosticCode::ConflictingNativeSymbol, "C import symbol conflicts with a generated Zen function"},
    {DiagnosticCode::UnexpectedNamedArgument, "function calls use positional arguments"},
    {DiagnosticCode::ExpectedImmutableParameter, "expected an explicitly typed immutable parameter"},
    {DiagnosticCode::InvalidStringEscape, "unsupported string escape"},
    {DiagnosticCode::InvalidByteLiteral, "invalid u8 literal"},
    {DiagnosticCode::GenericArgumentCountMismatch, "generic argument count does not match the parameter list"},
    {DiagnosticCode::UnsupportedGenericDeclaration,
        "bootstrap generics require a private declaration with unbounded type parameters"},
    {DiagnosticCode::DuplicateTypeParameter, "duplicate type parameter"},
    {DiagnosticCode::ExpectedGenericArguments, "generic call requires explicit type arguments"},
    {DiagnosticCode::UnsupportedGenericArgumentType, "expected a scalar or record generic type argument"},
    {DiagnosticCode::ExpectedPlainStorageRecord, "expected a record with accessible byte-copyable fields"},
    {DiagnosticCode::ExpectedGenericType, "expected a type argument"},
    {DiagnosticCode::ExpectedGenericInteger, "expected an unsigned integer argument"},
    {DiagnosticCode::UnsupportedVecElementType, "bootstrap Vec elements require a scalar type"},
    {DiagnosticCode::InvalidVecLength, "Vec length must be an unsigned 32-bit integer literal"},
    {DiagnosticCode::VecElementCountMismatch, "element count does not match the Vec length"},
    {DiagnosticCode::VecElementTypeMismatch, "Vec element must have type"},
    {DiagnosticCode::ExpectedVector, "indexed expression must be a Vec or Slice"},
    {DiagnosticCode::ExpectedLocalVec, "slice() requires a named local Vec binding"},
    {DiagnosticCode::ExpectedByteVec, "slice() requires a byte Vec in the bootstrap"},
    {DiagnosticCode::ExpectedSliceReceiver, "len() requires a Slice<u8> receiver"},
    {DiagnosticCode::InvalidWidenU16Operand, "as_u16() requires a u8 or u16 receiver"},
    {DiagnosticCode::SliceEscapesLocal, "cannot return a slice that may borrow a local value"},
    {DiagnosticCode::SliceFieldNeedsStableBorrow, "a stored slice must borrow from a parameter or static bytes"},
    {DiagnosticCode::BorrowedRecordReplacement, "cannot replace a record with borrowed slice fields through a pointer"},
    {DiagnosticCode::ScopedSliceRequiresCall,
        "this scoped slice requires a direct Zen call argument with a non-slice result or an immediate read using len() or a simple offset"},
    {DiagnosticCode::ExpectedScalarOperand, "expected a scalar expression"},
    {DiagnosticCode::ExpectedBooleanArms, "expected one true arm and one false arm"},
    {DiagnosticCode::DuplicateBooleanArm, "duplicate Boolean match arm"},
    {DiagnosticCode::ExpectedMatchArms, "expected either Boolean arms or tagged arms"},
    {DiagnosticCode::ExpectedTaggedArms, "expected two tagged match arms"},
    {DiagnosticCode::NonExhaustiveMatch, "match is missing a variant case"},
    {DiagnosticCode::DuplicateTaggedArm, "duplicate payload or empty match arm"},
    {DiagnosticCode::UnreachableMatchArm, "unreachable match arm"},
    {DiagnosticCode::ExpectedOptionalType, "optional constructor needs a Res result type"},
    {DiagnosticCode::ExpectedResultType, "Ok or Err constructor needs Res<T, E> as its expected type"},
    {DiagnosticCode::TryPlacement, ".try() requires a void statement, a whole local value, a call receiver, or a direct call argument"},
    {DiagnosticCode::TryErrorArgument, ".try() takes no arguments in the bootstrap"},
    {DiagnosticCode::TryRequiresResult, ".try() requires a Res<T, E> operand"},
    {DiagnosticCode::TryErrorTypeMismatch, ".try() requires a function returning Res with the same error type"},
    {DiagnosticCode::TryAfterOwnedArgument, "an earlier owned argument would be lost if .try() returns"},
    {DiagnosticCode::ExpectedTaggedPayload, "match pattern must agree with the case's payload"},
    {DiagnosticCode::ExpectedTaggedSubject, "tagged match requires a Res or variant subject"},
    {DiagnosticCode::ExpectedArmExpression, "expected a single value expression in the arm"},
    {DiagnosticCode::MissingGuardValue, "a guard block must end with a return value"},
    {DiagnosticCode::UnsupportedExpression, "expression is outside the bootstrap subset"},
    {DiagnosticCode::UnsupportedOperator, "unsupported operator"},
    {DiagnosticCode::UnknownMethod, "unknown method"},
    {DiagnosticCode::UnsupportedStatement, "expected a local binding or expression statement"},
    {DiagnosticCode::InvalidLocalAnnotation, "local type annotation requires a scalar or void"},
    {DiagnosticCode::UnsupportedMutableLocalType, "mutable local requires void, a scalar, a fixed Vec, an inferred record or an inferred Res"},
    {DiagnosticCode::ExpectedLoopStatements, "expected a statement in while body"},
    {DiagnosticCode::ExpectedLoopCondition, "while condition must be bool"},
    {DiagnosticCode::ExpectedGuardCondition, "return guard condition must be bool"},
    {DiagnosticCode::PatternGuardNeedsEmptyFallback, "pattern guard requires a payload-free fallback case"},
    {DiagnosticCode::ExpectedStatementExpression, "expected a statement expression"},
    {DiagnosticCode::UnsupportedTypeSyntax, "expected a named, applied, or unit type"},
    {DiagnosticCode::UnsupportedValueType, "expected a supported scalar, slice, optional, or record type"},
    {DiagnosticCode::ExpectedIntegerOperand, "expected an integer expression"},
    {DiagnosticCode::ExpectedUnsignedInteger, "expected an unsigned integer expression"},
    {DiagnosticCode::ExpectedNumericOperand, "expected a numeric expression"},
    {DiagnosticCode::ExpectedSignedOrFloat, "negation requires a signed integer or float"},
    {DiagnosticCode::ExpectedFloatType, "decimal literals require a floating-point type"},
    {DiagnosticCode::IntegerUsedAsBoolean, "integer expression cannot be used as bool"},
    {DiagnosticCode::ExpectedBooleanSubject, "match subject must have type bool"},
    {DiagnosticCode::MatchArmTypeMismatch, "match arms must yield the same type"},
    {DiagnosticCode::EqualityTypeMismatch, "equality operands must have the same type"},
    {DiagnosticCode::OperandTypeMismatch, "operands must have the same type"},
    {DiagnosticCode::ExpectedVoid, "expected void"},
    {DiagnosticCode::ReturnTypeMismatch, "return expression does not match the annotated type"},
    {DiagnosticCode::DuplicateFunction, "duplicate function name"},
    {DiagnosticCode::DuplicateParameter, "duplicate parameter name"},
    {DiagnosticCode::DuplicateLocal, "duplicate local declaration"},
    {DiagnosticCode::UninitializedLocal, "local read before initialization"},
    {DiagnosticCode::MissingReturnAnnotation, "expected an explicit return type"},
    {DiagnosticCode::MissingTailExpression, "function body needs a tail expression"},
    {DiagnosticCode::UnknownName, "unknown name"},
    {DiagnosticCode::UnknownFunction, "unknown function"},
    {DiagnosticCode::NotCallable, "local name is not callable"},
    {DiagnosticCode::ArgumentCountMismatch, "argument count does not match the function signature"},
    {DiagnosticCode::ArgumentTypeMismatch, "argument type does not match the parameter type"},
    {DiagnosticCode::IntegerOutOfRange, "integer literal does not fit"},
    {DiagnosticCode::FloatOutOfRange, "floating-point literal does not fit"},
    {DiagnosticCode::InvalidIntegerLiteral, "invalid integer literal"},
    {DiagnosticCode::IntegerLiteralTooLarge, "integer literal exceeds 64 bits"},
    {DiagnosticCode::ImmutableRebind, "cannot rebind an immutable name"},
    {DiagnosticCode::ExpectedPackageTarget, "expected a named StaticLibrary, Executable, or Test target"},
    {DiagnosticCode::ExpectedExecutableMain, "executable requires a local exported main with signature main*: () u8"},
    {DiagnosticCode::InvalidPackageArgument, "unexpected or repeated target argument"},
    {DiagnosticCode::MissingPackageArgument, "target needs source; Test also needs a library dependency and harness"},
    {DiagnosticCode::InvalidPackagePath, "expected a relative path in a plain string"},
    {DiagnosticCode::InvalidPackagePathList, "expected an array of package paths"},
    {DiagnosticCode::InvalidPackageDependencyList, "expected an array of package target names"},
    {DiagnosticCode::DuplicatePackageDependency, "duplicate package dependency"},
    {DiagnosticCode::UndeclaredPackageImport, "imported module is not a declared package dependency"},
    {DiagnosticCode::MissingPackageFile, "package input is not a regular file"},
    {DiagnosticCode::MissingPackageIncludeDir, "package include path is not a directory"},
    {DiagnosticCode::InvalidPackageNativeSource, "native source must be a C or C++ translation unit"},
    {DiagnosticCode::DuplicatePackageNativeSource, "duplicate native source in this target"},
    {DiagnosticCode::DuplicatePackageTarget, "duplicate package target"},
    {DiagnosticCode::UnknownPackageDependency, "unknown package dependency"},
    {DiagnosticCode::PackageDependencyCycle, "package dependency cycle"},
    {DiagnosticCode::UnsupportedPackageDependency, "package dependencies must be StaticLibrary targets"},
};

constexpr Message<InternalErrorCode> internal_messages[] = {
    {InternalErrorCode::UnknownDiagnosticCode, "unknown source diagnostic code"},
    {InternalErrorCode::UnknownScalarType, "unknown scalar type"},
    {InternalErrorCode::UnknownBuiltin, "unknown builtin"},
    {InternalErrorCode::ParserInitializationFailed, "could not initialize the Zen parser"},
    {InternalErrorCode::MissingSyntaxTree, "Tree-sitter returned no syntax tree"},
    {InternalErrorCode::InvalidGeneratedHeader, "generated interface could not be parsed"},
    {InternalErrorCode::UnknownBinaryOperation, "unknown binary operation"},
    {InternalErrorCode::InvalidParameterReference, "invalid IR parameter reference"},
    {InternalErrorCode::InvalidFunctionName, "invalid IR function name"},
    {InternalErrorCode::UndefinedRegister, "IR register is not defined in this region"},
    {InternalErrorCode::ConstantOutOfRange, "IR constant is outside its type's range"},
    {InternalErrorCode::InvalidEqualityTypes, "invalid IR equality types"},
    {InternalErrorCode::InvalidBinaryTypes, "invalid IR binary operand types"},
    {InternalErrorCode::InvalidZeroExtension, "invalid IR zero extension"},
    {InternalErrorCode::InvalidChoiceCondition, "IR choice condition must have type bool"},
    {InternalErrorCode::InvalidTrapCondition, "IR trap condition must have type bool"},
    {InternalErrorCode::InvalidMutableLocal, "invalid IR mutable local access"},
    {InternalErrorCode::InvalidTaggedValue, "invalid IR tagged value"},
    {InternalErrorCode::InvalidRecord, "invalid IR record"},
    {InternalErrorCode::InvalidRecordReplace, "invalid IR record replacement"},
    {InternalErrorCode::InvalidCallSignature, "invalid IR call signature"},
    {InternalErrorCode::InvalidCallArgument, "invalid IR call argument type"},
    {InternalErrorCode::DuplicateRegister, "IR register is already defined"},
    {InternalErrorCode::InvalidRegionResult, "invalid IR region result type"},
    {InternalErrorCode::InvalidVectorLength, "invalid IR vector length"},
    {InternalErrorCode::InvalidVectorElement, "invalid IR vector element type"},
    {InternalErrorCode::InvalidVectorBorrow, "invalid IR byte vector borrow"},
    {InternalErrorCode::InvalidSliceConstruction, "invalid IR slice construction"},
    {InternalErrorCode::InvalidByteStore, "invalid IR byte store"},
    {InternalErrorCode::InvalidByteCopy, "invalid IR byte copy"},
    {InternalErrorCode::InvalidRecordStorage, "invalid IR record storage"},
    {InternalErrorCode::InvalidStaticByteSlice, "invalid IR static byte slice"},
    {InternalErrorCode::InvalidSliceLength, "invalid IR slice length"},
    {InternalErrorCode::InvalidIndex, "invalid IR index"},
    {InternalErrorCode::UnknownIoOperation, "unknown I/O operation"},
    {InternalErrorCode::UnknownDriverError, "unknown driver error"},
};

constexpr Message<IoOperation> io_messages[] = {
    {IoOperation::OpenInput, "could not open input"},
    {IoOperation::ReadInput, "could not read input"},
    {IoOperation::OverwriteSource, "output would overwrite the source"},
    {IoOperation::OverwriteAdjacentHeader, "output would overwrite the automatically discovered header"},
    {IoOperation::OverwriteExplicitHeader, "output would overwrite the explicit header"},
    {IoOperation::OpenOutput, "could not open output"},
    {IoOperation::WriteOutput, "could not write output"},
    {IoOperation::CloseOutput, "could not close output"},
};

constexpr Message<DriverError> driver_messages[] = {
    {DriverError::Io, "I/O error"},
    {DriverError::OutOfMemory, "out of memory"},
    {DriverError::Internal, "internal compiler error"},
    {DriverError::Build, "build failed"},
};

// Direct indexing is safe only if every code appears once, in enum order.
template <typename Code, std::size_t N>
constexpr bool complete(const Message<Code> (&table)[N]) {
    if (N != static_cast<std::size_t>(Code::Count)) return false;
    for (std::size_t i = 0; i < N; ++i) {
        if (static_cast<std::size_t>(table[i].code) != i) return false;
    }
    return true;
}

static_assert(complete(source_messages));
static_assert(complete(internal_messages));
static_assert(complete(io_messages));
static_assert(complete(driver_messages));

template <typename Code, std::size_t N>
const char* message(const Message<Code> (&table)[N], Code code, InternalErrorCode invalid) {
    const auto index = static_cast<std::size_t>(code);
    if (index >= N) fail_internal(invalid);
    return table[index].text;
}

}  // namespace

void fail_internal(InternalErrorCode code) {
    const auto index = static_cast<std::size_t>(code);
    throw std::logic_error(index < std::size(internal_messages)
        ? internal_messages[index].text : unknown_internal_error);
}

void fail_io(IoOperation operation, std::string_view path, std::error_code error) {
    auto context = std::string(message(io_messages, operation, InternalErrorCode::UnknownIoOperation)) + quoted_path;
    context.append(path);
    context += '\'';
    throw std::system_error(error ? error : std::make_error_code(std::io_errc::stream), context);
}

void write_driver_error(std::ostream& out, DriverError kind, std::string_view detail) {
    out << driver_prefix << message(driver_messages, kind, InternalErrorCode::UnknownDriverError);
    if (!detail.empty()) out << message_separator << detail;
    out << '\n';
}

void write_diagnostic(std::ostream& out, std::string_view path,
                      std::string_view source, Diagnostic error) {
    const auto [begin, end] = error.span;
    out << path << ':' << begin << '-' << end << message_separator
        << message(source_messages, error.code, InternalErrorCode::UnknownDiagnosticCode);
    if (error.expected_scalar) out << ' ' << scalar_primitive(*error.expected_scalar).name;
    if (begin < end && end <= source.size()) {
        const auto excerpt = source_text(source, error.span);
        if (excerpt.find_first_of(line_breaks) == std::string_view::npos) {
            out << message_separator << excerpt;
        }
    }
    out << '\n';
}

}  // namespace zen
