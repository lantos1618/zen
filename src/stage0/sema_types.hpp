#pragma once

#include "sema.hpp"

#include <map>
#include <system_error>
#include <unordered_map>

namespace zen::sema_detail {

[[nodiscard]] StorageShape storage_shape(const ValueType& type, const CheckedModule& module);

using TraitNames = std::unordered_map<std::string_view, std::size_t>;
using TypeBindings = std::unordered_map<std::string_view, GenericType>;
using RecordApplication = std::pair<std::string_view, std::vector<GenericType>>;

struct RecordNames {
    TraitNames traits;
    std::unordered_map<std::string_view, RecordType> named;
    std::unordered_map<std::string_view, VariantType> variants;
    std::unordered_map<std::string_view, std::size_t> templates;
    std::unordered_map<std::string_view, std::size_t> constants;
    std::map<RecordApplication, RecordType> instances;

    [[nodiscard]] bool contains(std::string_view name) const {
        return named.count(name) || templates.count(name) || variants.count(name) || constants.count(name);
    }
};

struct PointerSyntax { TypeSyntaxId target; bool writable; };

[[nodiscard]] RecordNames with_record_instances(RecordNames records, const CheckedModule& module);

[[nodiscard]] inline std::optional<RecordType> find_visible_record(const RecordNames& records, std::string_view name) {
    const auto found = records.named.find(name);
    if (found == records.named.end()) return std::nullopt;
    return found->second;
}

[[nodiscard]] std::optional<RecordType> named_record(const Ast& ast, TypeSyntaxId id, const RecordNames& records,
                                                     const TypeBindings* types = nullptr);
[[nodiscard]] std::optional<ScalarType> named_scalar(const Ast& ast, TypeSyntaxId id,
                                                     const TypeBindings* types = nullptr);
[[nodiscard]] std::optional<GenericType> generic_type(const Ast& ast, TypeSyntaxId id, const RecordNames& records,
                                                      const TypeBindings* types = nullptr);
[[nodiscard]] TypeBindings bind_type_parameters(const Ast& ast, const std::vector<TypeParameter>& parameters,
                                                const std::vector<GenericType>& arguments);
[[nodiscard]] std::optional<RecordApplication> record_application(
    const Ast& ast, std::string_view name, const std::vector<TypeSyntaxId>& arguments,
    const RecordNames& records, const TypeBindings* types = nullptr);
[[nodiscard]] std::optional<RecordType> record_instance(const Ast& ast, std::string_view name,
                                                       const std::vector<TypeSyntaxId>& arguments,
                                                       const RecordNames& records, const TypeBindings* types = nullptr);
[[nodiscard]] std::optional<PointerSyntax> pointer_syntax(const Ast& ast, TypeSyntaxId id);
[[nodiscard]] VecType bind_vec_type(const Ast& ast, const std::vector<TypeSyntaxId>& arguments, Span span,
                                    const TypeBindings* types = nullptr);
[[nodiscard]] std::optional<VecType> applied_vec_type(const Ast& ast, TypeSyntaxId id,
                                                      const TypeBindings* types = nullptr);
[[nodiscard]] std::errc parse_unsigned(std::string_view digits, std::uint64_t& value);
[[nodiscard]] IntegerConstant parse_integer(std::string_view digits, Span span);

[[nodiscard]] ValueType native_result(const Ast& ast, TypeSyntaxId id);
[[nodiscard]] NativeParameter native_parameter(const Ast& ast, TypeSyntaxId id);
[[nodiscard]] std::optional<ScalarType> owned_integer_type(const Ast& ast, const RecordFieldDecl& field);
[[nodiscard]] ValueType resolve_record_field_type(const Ast& ast, TypeSyntaxId id, const RecordNames& records,
                                                  const TypeBindings& bindings);
enum class TraitPosition { Receiver, Parameter, Result };
[[nodiscard]] TraitType resolve_trait_type(const Ast& ast, TypeSyntaxId id,
                                           const RecordNames& records, TraitPosition position);
[[nodiscard]] CheckedFunction check_signature(const Ast& ast, const Function& declaration,
                                              const RecordNames& records, const TypeBindings* types = nullptr);

}
