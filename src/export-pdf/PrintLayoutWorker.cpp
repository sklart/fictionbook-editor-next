#include "PrintLayoutWorker.h"
#include "PrintPdfWriter.h"

#include <new>

namespace FbePrint {

PrintLayoutWorker::PrintLayoutWorker(const PrintNode& book)
    : book_(book), thread_(&PrintLayoutWorker::Run, this)
{
}

PrintLayoutWorker::~PrintLayoutWorker()
{
    {
        const std::lock_guard lock(mutex_);
        closing_ = true;
        pending_.reset();
    }
    changed_.notify_one();
    thread_.join();
}

void PrintLayoutWorker::Invalidate(std::uint64_t revision)
{
    const std::lock_guard lock(mutex_);
    revision_ = revision;
    pending_.reset();
    complete_.reset();
}

void PrintLayoutWorker::Submit(std::uint64_t revision, BookLayoutOptions options)
{
    {
        const std::lock_guard lock(mutex_);
        if (revision != revision_)
            return;
        pending_ = Request{revision, std::move(options)};
    }
    changed_.notify_one();
}

std::optional<PrintLayoutWorker::Result> PrintLayoutWorker::Take(std::uint64_t revision)
{
    const std::lock_guard lock(mutex_);
    if (!complete_ || complete_->revision != revision)
        return {};
    auto result = std::move(complete_);
    complete_.reset();
    return result;
}

void PrintLayoutWorker::Run()
{
    const auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    struct Apartment {
        HRESULT status;
        ~Apartment() { if (SUCCEEDED(status)) CoUninitialize(); }
    } apartment{initialized};
    ATL::CComPtr<IDWriteFactory> factory;
    const auto ready = FAILED(initialized) ? initialized :
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(&factory.p));
    for (;;) {
        Request request{};
        {
            std::unique_lock lock(mutex_);
            changed_.wait(lock, [&] { return closing_ || pending_.has_value(); });
            if (closing_)
                return;
            request = std::move(*pending_);
            pending_.reset();
        }
        Result result{request.revision, ready, {}};
        const auto cancelled = [&] { return closing_ || revision_ != request.revision; };
        if (SUCCEEDED(ready) && !cancelled()) {
            try {
                result.status = LayoutPrintBook(*factory, nullptr, book_, request.options, result.plan, cancelled);
                if (SUCCEEDED(result.status))
                    result.status = CheckPrintFontEmbedding(*factory, result.plan, cancelled);
            } catch (const std::bad_alloc&) {
                result.status = E_OUTOFMEMORY;
            } catch (const ATL::CAtlException& error) {
                result.status = error.m_hr;
            } catch (...) {
                result.status = E_FAIL;
            }
        }
        const std::lock_guard lock(mutex_);
        if (!cancelled())
            complete_ = std::move(result);
    }
}

}
