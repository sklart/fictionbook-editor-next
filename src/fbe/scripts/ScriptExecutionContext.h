#pragma once
#include <atlstr.h>
#include <atlcomcli.h>
#include <cstddef>
#include <vector>
#include <memory>

namespace FbeScripts {
inline CString AbsoluteScriptPath(const CString& input)
{
    if (input.IsEmpty() || wcslen(input) != static_cast<size_t>(input.GetLength())) return CString();
    const DWORD size = ::GetFullPathNameW(input, 0, NULL, NULL);
    if (!size || size > 32768) return CString();
    std::vector<wchar_t> buffer(size);
    const DWORD written = ::GetFullPathNameW(input, size, buffer.data(), NULL);
    if (!written || written >= size) return CString();
    CString path(buffer.data()); path.Replace(L'/', L'\\'); return path;
}
struct ScriptResourceLifetime {
    virtual ~ScriptResourceLifetime() = default;
    virtual bool IsCancelled() const { return false; }
};
struct BatchScriptInvocation {
    CString arguments = L"{}", result = L"null", errorMessage;
    bool cancelled = false;
    bool noninteractive = false;
    bool collectMessages = false;
    std::vector<CString> messages;
    CString interaction;
};
struct ScriptExecutionContext {
    CString path, uid; long token;
    std::shared_ptr<ScriptResourceLifetime> documentResources, progressResources;
    CString lastScriptingError;
    unsigned loggedMessages = 0;
    std::shared_ptr<ScriptResourceLifetime> statusResources;
    BatchScriptInvocation* batchInvocation = nullptr;
    bool enterBatchChild = false;
    bool batchMode = false;
    bool classicCompatibility = false;
    std::vector<CComPtr<IDispatch>> markupUndoDocuments;
};
inline std::vector<ScriptExecutionContext>& ExecutionContexts()
{
    static thread_local std::vector<ScriptExecutionContext> contexts;
    return contexts;
}
inline long PushExecutionContext(const CString& path, const CString& uid, bool inheritNativeInvocation = false)
{
    static thread_local long nextToken = 0;
    if (nextToken == LONG_MAX) nextToken = 0;
    const long token = ++nextToken;
    auto& stack = ExecutionContexts();
    ScriptExecutionContext context{};
    context.path = path;
    context.uid = uid;
    context.token = token;
    if (inheritNativeInvocation && !stack.empty() && stack.back().enterBatchChild &&
        path.CompareNoCase(stack.back().path) == 0) {
        context.batchInvocation = stack.back().batchInvocation;
        stack.back().enterBatchChild = false;
    }
    if (!stack.empty()) {
        context.batchMode = stack.back().batchMode;
        context.classicCompatibility = stack.back().classicCompatibility;
    }
    stack.push_back(std::move(context));
    return token;
}
inline bool PopExecutionContext(long token)
{
    auto& stack = ExecutionContexts();
    if (stack.empty() || stack.back().token != token) return false;
    stack.pop_back(); return true;
}
inline const ScriptExecutionContext* CurrentExecutionContext()
{
    const auto& stack = ExecutionContexts();
    return stack.empty() ? NULL : &stack.back();
}
inline bool UsesClassicCompatibility()
{
    const auto* context = CurrentExecutionContext();
    return context && context->classicCompatibility;
}
inline bool HasMarkupUndoUnit(IDispatch* document)
{
    for (auto& context : ExecutionContexts())
        for (auto& owner : context.markupUndoDocuments)
            if (owner.IsEqualObject(document)) return true;
    return false;
}
inline void ForgetMarkupUndoUnit(IDispatch* document, long token = 0)
{
    auto& stack = ExecutionContexts();
    for (auto context = stack.rbegin(); context != stack.rend(); ++context) {
        if (token && context->token != token) continue;
        auto& documents = context->markupUndoDocuments;
        for (auto index = documents.size(); index > 0; --index) {
            if (documents[index - 1].IsEqualObject(document)) {
                documents.erase(documents.begin() + static_cast<std::ptrdiff_t>(index - 1));
                return;
            }
        }
    }
}
inline bool ScriptCancellationRequested()
{
    for (const auto& context : ExecutionContexts())
        if (context.progressResources && context.progressResources->IsCancelled()) return true;
    return false;
}
inline BatchScriptInvocation* NoninteractiveInvocation()
{
    const auto& stack = ExecutionContexts();
    for (auto context = stack.rbegin(); context != stack.rend(); ++context)
        if (context->batchInvocation && context->batchInvocation->noninteractive)
            return context->batchInvocation;
    return nullptr;
}
class ScriptExecutionScope
{
    size_t m_depth;
public:
    explicit ScriptExecutionScope(const CString& path, BatchScriptInvocation* invocation = nullptr, bool batch = false)
        : m_depth(ExecutionContexts().size())
    {
        PushExecutionContext(AbsoluteScriptPath(path), CString());
        auto& context = ExecutionContexts().back();
        context.batchInvocation = invocation;
        context.enterBatchChild = invocation != nullptr;
        context.batchMode = context.batchMode || batch || invocation != nullptr;
    }
    ~ScriptExecutionScope() { ExecutionContexts().resize(m_depth); }
    ScriptExecutionScope(const ScriptExecutionScope&) = delete;
    ScriptExecutionScope& operator=(const ScriptExecutionScope&) = delete;
};
}
