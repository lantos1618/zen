#include "diagnostic.hpp"

#include "primitives.hpp"

#include <ostream>
#include <stdexcept>
#include <string>

namespace zen {
namespace {

std::string_view diagnostic_message(DiagnosticCode code) {
    switch (code) {
    case DiagnosticCode::InvalidSyntax: return "invalid Zen syntax";
    case DiagnosticCode::SourceTooLarge: return "source is too large for Tree-sitter";
    case DiagnosticCode::ExpectedIdentifier: return "expected an identifier";
    case DiagnosticCode::ExpectedFunction: return "expected at least one function declaration";
    case DiagnosticCode::ExpectedSiblingModule: return "bootstrap imports require a sibling module name";
    case DiagnosticCode::DuplicateImportedModule: return "module already imported";
    case DiagnosticCode::UnsupportedImportReexport: return "bootstrap imports cannot re-export a name";
    case DiagnosticCode::ImportSelf: return "module cannot import itself";
    case DiagnosticCode::ImportCycle: return "cyclic interface import";
    case DiagnosticCode::UnsupportedImportedModule: return "imported bootstrap source modules cannot have their own imports";
    case DiagnosticCode::UnknownImportedName: return "imported module has no exported name";
    case DiagnosticCode::DuplicateImportedName: return "duplicate imported name";
    case DiagnosticCode::PrivateInterfaceType: return "public interface uses a type that is not exported";
    case DiagnosticCode::ExpectedPlainFunction: return "expected a plain function declaration";
    case DiagnosticCode::ExpectedInterfaceSignature: return "expected an exported function signature";
    case DiagnosticCode::UnsupportedImportedInterface: return "bootstrap interface imports cannot declare native bindings";
    case DiagnosticCode::HeaderMismatch: return "header declarations differ from the implementation's exports";
    case DiagnosticCode::MissingFunctionBody: return "public function is missing an implementation";
    case DiagnosticCode::InterfaceParameterMismatch: return "implementation parameters must match the public signature";
    case DiagnosticCode::InterfaceResultMismatch: return "implementation return type must match the public signature";
    case DiagnosticCode::ExpectedPlainRecord: return "expected a plain record declaration";
    case DiagnosticCode::ExpectedPlainRecordField: return "expected a plain record field with a type";
    case DiagnosticCode::ExpectedRecordFields: return "record needs at least one field";
    case DiagnosticCode::UnsupportedRecordFieldType: return "unsupported bootstrap record field type";
    case DiagnosticCode::RecursiveRecordField: return "record field creates a by-value cycle";
    case DiagnosticCode::DuplicateRecord: return "record name conflicts with another declaration or type";
    case DiagnosticCode::DuplicateRecordField: return "duplicate record field";
    case DiagnosticCode::ExpectedTraitSignature: return "expected a trait method signature";
    case DiagnosticCode::ExpectedImpl: return "expected .impl for a trait implementation";
    case DiagnosticCode::ExpectedMethodBinding: return "expected method = function in a trait implementation";
    case DiagnosticCode::ExpectedImplSignature: return "expected a starred method signature in a module header";
    case DiagnosticCode::DuplicateTrait: return "trait name conflicts with another declaration or type";
    case DiagnosticCode::DuplicateTraitMethod: return "method already declared or implemented";
    case DiagnosticCode::InvalidImplTarget: return "trait implementation requires a visible record type";
    case DiagnosticCode::UnknownTrait: return "unknown trait";
    case DiagnosticCode::UnsatisfiedTraitBound: return "type argument does not implement the required trait";
    case DiagnosticCode::UnexpectedTraitMethod: return "method does not belong to this trait";
    case DiagnosticCode::MissingTraitMethod: return "implementation is missing a required trait method";
    case DiagnosticCode::TraitSignatureMismatch: return "function signature does not match the trait method";
    case DiagnosticCode::RecordFieldCountMismatch: return "record constructor needs every field";
    case DiagnosticCode::ExpectedNamedField: return "record constructor arguments must name their fields";
    case DiagnosticCode::UnknownRecordField: return "unknown record field";
    case DiagnosticCode::PrivateRecordField: return "record field is private";
    case DiagnosticCode::InvalidOwnedField: return "an owning field must be private";
    case DiagnosticCode::InvalidMutableReceiver: return "a mutable receiver requires a named mutable record and writable fields";
    case DiagnosticCode::InvalidSharedReceiver: return "a read-only receiver requires a named record";
    case DiagnosticCode::InvalidMethodReceiver: return "method must take its record or a pointer to it first";
    case DiagnosticCode::ExpectedWritableRecord: return "replace requires a writable record borrow";
    case DiagnosticCode::ConflictingRecordBorrow: return "mutable record borrow overlaps another borrow";
    case DiagnosticCode::OverwriteLiveOwner: return "cannot overwrite an owned value before releasing or moving it";
    case DiagnosticCode::MoveThroughBorrow: return "cannot move an owning field through a borrowed record";
    case DiagnosticCode::ExpectedBorrowedPointer:
        return "expected an optional owning pointer field reached through a read-only receiver";
    case DiagnosticCode::ExpectedOwnedByteStorage: return "expected Res<OwnedPtr<u8>> for the destination";
    case DiagnosticCode::InvalidNativeSliceSignature:
        return "a C slice result requires one Res<Ptr<u8>> parameter and may take additional scalars";
    case DiagnosticCode::UseAfterMove: return "use of a value after ownership was moved";
    case DiagnosticCode::UnreleasedOwner: return "owned value must be released or moved";
    case DiagnosticCode::InconsistentOwnership: return "control flow changes which owned values are live";
    case DiagnosticCode::ExpectedRecordReceiver: return "field access requires a record";
    case DiagnosticCode::ExpectedPlainVariant: return "expected a plain tagged variant declaration";
    case DiagnosticCode::ExpectedVariantCases: return "expected at least two variant cases";
    case DiagnosticCode::UnsupportedVariantPayload: return "variant payload must be a scalar or record";
    case DiagnosticCode::DuplicateVariantType: return "variant name conflicts with another declaration or type";
    case DiagnosticCode::DuplicateVariantTag: return "duplicate variant tag";
    case DiagnosticCode::UnknownVariantTag: return "tag does not match the constructor or pattern for this type";
    case DiagnosticCode::ExpectedConstantGroup: return "expected a constant group";
    case DiagnosticCode::ExpectedConstantLiteral: return "expected a string literal or a typed integer literal";
    case DiagnosticCode::ExpectedConstantIntegerType: return "expected an integer type for this constant";
    case DiagnosticCode::DuplicateConstantGroup: return "duplicate constant group";
    case DiagnosticCode::DuplicateConstantMember: return "duplicate constant group member";
    case DiagnosticCode::UnknownConstantMember: return "unknown constant group member";
    case DiagnosticCode::ExpectedForeignSignature: return "expected a private, non-generic foreign signature";
    case DiagnosticCode::UnknownForeignDeclaration: return "ffi.bind requires a foreign signature declared in this file";
    case DiagnosticCode::UnknownForeignHost: return "unknown ffi.bind host";
    case DiagnosticCode::DuplicateForeignHostBinding: return "duplicate ffi.bind for this function and host";
    case DiagnosticCode::MissingForeignHostBinding: return "missing ffi.bind for the selected host";
    case DiagnosticCode::UnsupportedForeignAdapter: return "the bootstrap C backend cannot emit a JavaScript import";
    case DiagnosticCode::InvalidNativeHeader: return "expected a C header path without escapes";
    case DiagnosticCode::InvalidNativeSymbol: return "expected a C identifier in the symbol string";
    case DiagnosticCode::ExpectedScalarNativeType:
        return "C import result must be scalar, unit, Res<OwnedPtr<u8>>, or Slice<u8>";
    case DiagnosticCode::ExpectedNativeParameter:
        return "C import parameter must be scalar, a byte slice, or a supported byte pointer";
    case DiagnosticCode::ExpectedMutableByteBuffer: return "MutSlice<u8> requires a named mutable byte Vec";
    case DiagnosticCode::DuplicateNativeBinding: return "C binding name conflicts with another declaration";
    case DiagnosticCode::ConflictingNativeSymbol: return "C import symbol conflicts with a generated Zen function";
    case DiagnosticCode::UnexpectedNamedArgument: return "function calls use positional arguments";
    case DiagnosticCode::ExpectedImmutableParameter:
        return "expected an explicitly typed immutable parameter";
    case DiagnosticCode::ExpectedIntegerLiteral: return "expected an integer literal";
    case DiagnosticCode::InvalidStringEscape: return "unsupported string escape";
    case DiagnosticCode::GenericArgumentCountMismatch: return "generic argument count does not match the parameter list";
    case DiagnosticCode::UnsupportedGenericDeclaration: return "bootstrap generics require a private declaration with unbounded type parameters";
    case DiagnosticCode::DuplicateTypeParameter: return "duplicate type parameter";
    case DiagnosticCode::ExpectedGenericArguments: return "generic call requires explicit type arguments";
    case DiagnosticCode::UnsupportedGenericArgumentType: return "expected a scalar or record generic type argument";
    case DiagnosticCode::ExpectedPlainStorageRecord: return "expected a record with accessible byte-copyable fields";
    case DiagnosticCode::ExpectedGenericType: return "expected a type argument";
    case DiagnosticCode::ExpectedGenericInteger: return "expected an unsigned integer argument";
    case DiagnosticCode::UnsupportedVecElementType: return "bootstrap Vec elements require a scalar type";
    case DiagnosticCode::InvalidVecLength: return "Vec length must be an unsigned 32-bit integer literal";
    case DiagnosticCode::VecElementCountMismatch: return "element count does not match the Vec length";
    case DiagnosticCode::VecElementTypeMismatch: return "Vec element must have type";
    case DiagnosticCode::ExpectedVector: return "indexed expression must be a Vec or Slice";
    case DiagnosticCode::ExpectedLocalVec: return "slice() requires a named local Vec binding";
    case DiagnosticCode::ExpectedByteVec: return "slice() requires a byte Vec in the bootstrap";
    case DiagnosticCode::ExpectedSliceReceiver: return "len() requires a Slice<u8> receiver";
    case DiagnosticCode::InvalidWidenU16Operand: return "as_u16() requires a u8 or u16 receiver";
    case DiagnosticCode::SliceEscapesLocal: return "cannot return a slice that may borrow a local value";
    case DiagnosticCode::SliceFieldNeedsStableBorrow: return "a stored slice must borrow from a parameter or static bytes";
    case DiagnosticCode::BorrowedRecordReplacement: return "cannot replace a record with borrowed slice fields through a pointer";
    case DiagnosticCode::ScopedSliceRequiresCall:
        return "this scoped slice requires a direct Zen call argument with a non-slice result or an immediate len() read";
    case DiagnosticCode::ExpectedScalarOperand: return "expected a scalar expression";
    case DiagnosticCode::ExpectedBooleanArms: return "expected one true arm and one false arm";
    case DiagnosticCode::DuplicateBooleanArm: return "duplicate Boolean match arm";
    case DiagnosticCode::ExpectedMatchArms: return "expected either Boolean arms or tagged arms";
    case DiagnosticCode::ExpectedTaggedArms: return "expected two tagged match arms";
    case DiagnosticCode::NonExhaustiveMatch: return "match is missing a variant case";
    case DiagnosticCode::DuplicateTaggedArm: return "duplicate payload or empty match arm";
    case DiagnosticCode::UnreachableMatchArm: return "unreachable match arm";
    case DiagnosticCode::ExpectedOptionalType: return "optional constructor needs a Res result type";
    case DiagnosticCode::ExpectedResultType: return "Ok or Err constructor needs Res<T, E> as its expected type";
    case DiagnosticCode::TryPlacement: return ".try() requires a whole local value, a call receiver, or a direct call argument";
    case DiagnosticCode::TryAfterOwnedArgument: return "an earlier owned argument would be lost if .try() returns";
    case DiagnosticCode::TryErrorArgument: return ".try() takes no arguments in the bootstrap";
    case DiagnosticCode::TryRequiresResult: return ".try() requires a Res<T, E> operand";
    case DiagnosticCode::TryErrorTypeMismatch: return ".try() requires a function returning Res with the same error type";
    case DiagnosticCode::ExpectedTaggedPayload: return "match pattern must agree with the case's payload";
    case DiagnosticCode::ExpectedTaggedSubject: return "tagged match requires a Res or variant subject";
    case DiagnosticCode::ExpectedArmExpression: return "expected a single value expression in the arm";
    case DiagnosticCode::UnsupportedExpression:
        return "expression is outside the bootstrap subset";
    case DiagnosticCode::UnsupportedOperator: return "unsupported operator";
    case DiagnosticCode::UnknownMethod: return "unknown method";
    case DiagnosticCode::UnsupportedStatement:
        return "expected a local binding or expression statement";
    case DiagnosticCode::ExpectedPlainBinding:
        return "expected a plain local binding: name = expression";
    case DiagnosticCode::UnsupportedMutableLocalType: return "mutable local requires a scalar, fixed Vec, or inferred record";
    case DiagnosticCode::ExpectedLoopStatements: return "expected a statement in while body";
    case DiagnosticCode::ExpectedLoopCondition: return "while condition must be bool";
    case DiagnosticCode::ExpectedGuardCondition: return "return guard condition must be bool";
    case DiagnosticCode::PatternGuardNeedsEmptyFallback: return "pattern guard requires a payload-free fallback case";
    case DiagnosticCode::ExpectedStatementExpression: return "expected a statement expression";
    case DiagnosticCode::UnsupportedTypeSyntax: return "expected a named, applied, or unit type";
    case DiagnosticCode::UnsupportedValueType: return "expected a supported scalar, slice, optional, or record type";
    case DiagnosticCode::ExpectedIntegerOperand: return "expected an integer expression";
    case DiagnosticCode::ExpectedUnsignedInteger: return "expected an unsigned integer expression";
    case DiagnosticCode::ExpectedNumericOperand: return "expected a numeric expression";
    case DiagnosticCode::ExpectedSignedOrFloat: return "negation requires a signed integer or float";
    case DiagnosticCode::ExpectedFloatType: return "decimal literals require a floating-point type";
    case DiagnosticCode::IntegerUsedAsBoolean: return "integer expression cannot be used as bool";
    case DiagnosticCode::ExpectedBooleanSubject: return "match subject must have type bool";
    case DiagnosticCode::MatchArmTypeMismatch: return "match arms must yield the same type";
    case DiagnosticCode::EqualityTypeMismatch: return "equality operands must have the same type";
    case DiagnosticCode::OperandTypeMismatch: return "operands must have the same type";
    case DiagnosticCode::ReturnTypeMismatch: return "return expression does not match the annotated type";
    case DiagnosticCode::DuplicateFunction: return "duplicate function name";
    case DiagnosticCode::DuplicateParameter: return "duplicate parameter name";
    case DiagnosticCode::DuplicateLocal: return "duplicate local declaration";
    case DiagnosticCode::MissingReturnAnnotation: return "expected an explicit return type";
    case DiagnosticCode::MissingTailExpression: return "function body needs a tail expression";
    case DiagnosticCode::UnknownName: return "unknown name";
    case DiagnosticCode::UnknownFunction: return "unknown function";
    case DiagnosticCode::NotCallable: return "local name is not callable";
    case DiagnosticCode::ArgumentCountMismatch: return "argument count does not match the function signature";
    case DiagnosticCode::ArgumentTypeMismatch: return "argument type does not match the parameter type";
    case DiagnosticCode::IntegerOutOfRange: return "integer literal does not fit";
    case DiagnosticCode::FloatOutOfRange: return "floating-point literal does not fit";
    case DiagnosticCode::InvalidIntegerLiteral: return "invalid integer literal";
    case DiagnosticCode::IntegerLiteralTooLarge: return "integer literal exceeds 64 bits";
    case DiagnosticCode::ImmutableRebind: return "cannot rebind an immutable name";
    case DiagnosticCode::ExpectedPackageTarget: return "expected a named StaticLibrary, Executable, or Test target";
    case DiagnosticCode::ExpectedExecutableMain: return "executable requires a local exported main with signature main*: () u8";
    case DiagnosticCode::InvalidPackageArgument: return "unexpected or repeated target argument";
    case DiagnosticCode::MissingPackageArgument: return "target needs source; Test also needs a library dependency and harness";
    case DiagnosticCode::InvalidPackagePath: return "expected a relative path in a plain string";
    case DiagnosticCode::InvalidPackagePathList: return "expected an array of package paths";
    case DiagnosticCode::InvalidPackageDependencyList: return "expected an array of package target names";
    case DiagnosticCode::DuplicatePackageDependency: return "duplicate package dependency";
    case DiagnosticCode::UndeclaredPackageImport: return "imported module is not a declared package dependency";
    case DiagnosticCode::MissingPackageFile: return "package input is not a regular file";
    case DiagnosticCode::MissingPackageIncludeDir: return "package include path is not a directory";
    case DiagnosticCode::InvalidPackageNativeSource: return "native source must be a C or C++ translation unit";
    case DiagnosticCode::DuplicatePackageNativeSource: return "duplicate native source in this target";
    case DiagnosticCode::DuplicatePackageTarget: return "duplicate package target";
    case DiagnosticCode::UnknownPackageDependency: return "unknown package dependency";
    case DiagnosticCode::PackageDependencyCycle: return "package dependency cycle";
    case DiagnosticCode::UnsupportedPackageDependency: return "only Executable and Test may depend on a StaticLibrary";
    }
    fail_internal(InternalErrorCode::UnknownDiagnosticCode);
}

const char* internal_error_message(InternalErrorCode code) {
    switch (code) {
    case InternalErrorCode::UnknownDiagnosticCode: return "unknown source diagnostic code";
    case InternalErrorCode::UnknownScalarType: return "unknown scalar type";
    case InternalErrorCode::UnknownBuiltin: return "unknown builtin";
    case InternalErrorCode::ParserInitializationFailed: return "could not initialize the Zen parser";
    case InternalErrorCode::MissingSyntaxTree: return "Tree-sitter returned no syntax tree";
    case InternalErrorCode::InvalidGeneratedHeader: return "generated interface could not be parsed";
    case InternalErrorCode::UnknownBinaryOperation: return "unknown binary operation";
    case InternalErrorCode::InvalidParameterReference: return "invalid IR parameter reference";
    case InternalErrorCode::InvalidFunctionName: return "invalid IR function name";
    case InternalErrorCode::UndefinedRegister: return "IR register is not defined in this region";
    case InternalErrorCode::ConstantOutOfRange: return "IR constant is outside its type's range";
    case InternalErrorCode::InvalidEqualityTypes: return "invalid IR equality types";
    case InternalErrorCode::InvalidBinaryTypes: return "invalid IR binary operand types";
    case InternalErrorCode::InvalidZeroExtension: return "invalid IR zero extension";
    case InternalErrorCode::InvalidChoiceCondition: return "IR choice condition must have type bool";
    case InternalErrorCode::InvalidTrapCondition: return "IR trap condition must have type bool";
    case InternalErrorCode::InvalidMutableLocal: return "invalid IR mutable local access";
    case InternalErrorCode::InvalidTaggedValue: return "invalid IR tagged value";
    case InternalErrorCode::InvalidRecord: return "invalid IR record";
    case InternalErrorCode::InvalidRecordReplace: return "invalid IR record replacement";
    case InternalErrorCode::InvalidCallSignature: return "invalid IR call signature";
    case InternalErrorCode::InvalidCallArgument: return "invalid IR call argument type";
    case InternalErrorCode::DuplicateRegister: return "IR register is already defined";
    case InternalErrorCode::InvalidRegionResult: return "invalid IR region result type";
    case InternalErrorCode::InvalidVectorLength: return "invalid IR vector length";
    case InternalErrorCode::InvalidVectorElement: return "invalid IR vector element type";
    case InternalErrorCode::InvalidVectorBorrow: return "invalid IR byte vector borrow";
    case InternalErrorCode::InvalidSliceConstruction: return "invalid IR slice construction";
    case InternalErrorCode::InvalidByteStore: return "invalid IR byte store";
    case InternalErrorCode::InvalidByteCopy: return "invalid IR byte copy";
    case InternalErrorCode::InvalidRecordStorage: return "invalid IR record storage";
    case InternalErrorCode::InvalidStaticByteSlice: return "invalid IR static byte slice";
    case InternalErrorCode::InvalidSliceLength: return "invalid IR slice length";
    case InternalErrorCode::InvalidIndex: return "invalid IR index";
    case InternalErrorCode::UnknownIoOperation: return "unknown I/O operation";
    case InternalErrorCode::UnknownDriverError: return "unknown driver error";
    }
    return "unknown internal error code";
}

std::string_view io_message(IoOperation operation) {
    switch (operation) {
    case IoOperation::OpenInput: return "could not open input";
    case IoOperation::ReadInput: return "could not read input";
    case IoOperation::OverwriteSource: return "output would overwrite the source";
    case IoOperation::OverwriteAdjacentHeader: return "output would overwrite the automatically discovered header";
    case IoOperation::OverwriteExplicitHeader: return "output would overwrite the explicit header";
    case IoOperation::OpenOutput: return "could not open output";
    case IoOperation::WriteOutput: return "could not write output";
    case IoOperation::CloseOutput: return "could not close output";
    }
    fail_internal(InternalErrorCode::UnknownIoOperation);
}

std::string_view driver_message(DriverError kind) {
    switch (kind) {
    case DriverError::Io: return "I/O error";
    case DriverError::OutOfMemory: return "out of memory";
    case DriverError::Internal: return "internal compiler error";
    case DriverError::Build: return "build failed";
    }
    fail_internal(InternalErrorCode::UnknownDriverError);
}

}  // namespace

void fail_internal(InternalErrorCode code) {
    throw std::logic_error(internal_error_message(code));
}

void fail_io(IoOperation operation, std::string_view path, std::error_code error) {
    auto context = std::string(io_message(operation)) + " '";
    context.append(path);
    context += '\'';
    throw std::system_error(error ? error : std::make_error_code(std::io_errc::stream), context);
}

void write_driver_error(std::ostream& out, DriverError kind, std::string_view detail) {
    out << "zen: " << driver_message(kind);
    if (!detail.empty()) out << ": " << detail;
    out << '\n';
}

void write_diagnostic(std::ostream& out, std::string_view path,
                      std::string_view source, Diagnostic error) {
    const auto [begin, end] = error.span;
    out << path << ':' << begin << '-' << end << ": " << diagnostic_message(error.code);
    if (error.expected_scalar) out << ' ' << scalar_primitive(*error.expected_scalar).name;
    if (begin < end && end <= source.size()) {
        const auto excerpt = source_text(source, error.span);
        if (excerpt.find_first_of("\r\n") == std::string_view::npos) {
            out << ": " << excerpt;
        }
    }
    out << '\n';
}

}  // namespace zen
