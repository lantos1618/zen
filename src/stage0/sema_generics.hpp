#pragma once

#include "sema_body.hpp"

#include <deque>
#include <map>
#include <utility>

namespace zen::sema_detail {

// A shared method name has no unambiguous free function.
using GenericFunctionNames = std::unordered_map<std::string_view, std::optional<std::size_t>>;

struct GenericFunctionScope {
    GenericFunctionNames generics;
    FunctionNames functions;
    MethodNames methods;
    RecordNames records;
    std::size_t first_record;
    std::size_t end_record;
};

class GenericFunctions {
public:
    GenericFunctions(const std::shared_ptr<const Ast>& source, CheckedModule& module,
                     const RecordNames& records, GenericFunctionNames imports)
        : source_(source), module_(module), records_(records),
          declarations_(std::move(imports)), first_local_(module.generic_functions.size()) {}

    void declare(std::string_view name, const Function& function);
    [[nodiscard]] bool contains(std::string_view name) const { return declarations_.count(name) != 0; }
    void capture_scope(const FunctionNames& functions, const MethodNames& methods);
    [[nodiscard]] std::optional<std::size_t> find(std::string_view name,
                                                  const GenericFunctionScope* scope = nullptr) const;
    [[nodiscard]] FunctionId specialize(const Ast& caller, const RecordNames& records, const GenericCall& call,
                                       Span span, const TypeBindings* bindings, const GenericFunctionScope* scope);
    [[nodiscard]] FunctionId infer(std::size_t declaration, const std::vector<std::optional<ValueType>>& arguments,
                                   Span use);
    [[nodiscard]] std::optional<std::size_t> find_method(std::string_view name, RecordType receiver,
                                                        const GenericFunctionScope* scope) const;
    [[nodiscard]] std::optional<std::size_t> find_method(std::string_view name, ScalarType receiver,
                                                        const GenericFunctionScope* scope) const;
    void check_instances(const FunctionNames& functions, const MethodNames& methods, std::uint32_t first_native);

private:
    [[nodiscard]] FunctionId instantiate(std::size_t definition, std::vector<GenericType> arguments, Span use);

    struct Instance {
        const Ast& source;
        const Function* declaration;
        TypeBindings types;
        FunctionId function;
        const GenericFunctionScope* foreign_scope;
        std::optional<RecordNames> foreign_records;
        Span use;
    };

    const std::shared_ptr<const Ast>& source_;
    CheckedModule& module_;
    const RecordNames& records_;
    GenericFunctionNames declarations_;
    std::size_t first_local_;
    std::map<std::pair<std::size_t, std::vector<GenericType>>, FunctionId> cache_;
    // Checking an instance can append another while its bindings are borrowed.
    std::deque<Instance> instances_;
};

}
