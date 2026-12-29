#pragma once

#include "../../StartupTrace.h"

// UI-thread-only timing for one Settings invocation. Sinks and privacy rules
// are owned by StartupTrace. No clock or UI queries are made with trace off.
class SettingsOpenTrace
{
	inline static thread_local SettingsOpenTrace* current = nullptr;
	inline static thread_local unsigned long sequence = 0;
	SettingsOpenTrace* previous = nullptr;
	unsigned long id = 0;
	unsigned long nextStage = 0;
	unsigned long activeStage = 0;
	LONGLONG frequency = 0;
	LONGLONG openedAt = 0;
	LONGLONG modalAt = 0;
	double accounted = 0;
	double slowest = 0;
	unsigned long slowestStage = 0;
	unsigned long modalStage = 0;
	bool ready = false;
	bool closed = false;

	static LONGLONG Now() noexcept
	{
		LARGE_INTEGER value{};
		::QueryPerformanceCounter(&value);
		return value.QuadPart;
	}

	double Elapsed(LONGLONG since) const noexcept
	{
		return static_cast<double>(Now() - since) * 1000.0 / static_cast<double>(frequency);
	}

	void Account(unsigned long stage, double duration) noexcept
	{
		if(ready) return;
		accounted += duration;
		if(duration <= slowest) return;
		slowest = duration;
		slowestStage = stage;
	}

	void Record(const wchar_t* code, const wchar_t* value, bool warning = false) const noexcept
	{
		try {
			CString details;
			details.Format(L"settings_open_id=%lu; %s", id, value);
			if(warning) StartupTrace::Warning(L"settings", code, details);
			else StartupTrace::Event(L"settings", code, details);
		} catch(...) {
			// A diagnostics allocation or write error must not affect Settings.
		}
	}

public:
	explicit SettingsOpenTrace(const wchar_t* route, bool begin = true) noexcept
	{
		LARGE_INTEGER value{};
		if(!begin || !StartupTrace::Enabled() || !::QueryPerformanceFrequency(&value) || value.QuadPart <= 0) return;
		frequency = value.QuadPart;
		openedAt = Now();
		previous = current;
		current = this;
		id = ++sequence;
		wchar_t details[100]{};
		_snwprintf_s(details, _TRUNCATE, L"settings_route=%s; first=%d", route, id == 1 ? 1 : 0);
		Record(L"settings.command.begin", details);
	}

	~SettingsOpenTrace() noexcept
	{
		if(!id) return;
		if(!closed) Close(L"aborted");
		current = previous;
	}

	SettingsOpenTrace(const SettingsOpenTrace&) = delete;
	SettingsOpenTrace& operator=(const SettingsOpenTrace&) = delete;

	static SettingsOpenTrace* Current() noexcept { return current; }

	static void Detail(const wchar_t* code, const wchar_t* value) noexcept
	{
		if(current) current->Record(code, value);
	}

	static void Count(const wchar_t* code, size_t count) noexcept
	{
		if(!current) return;
		wchar_t value[48]{};
		_snwprintf_s(value, _TRUNCATE, L"count=%zu", count);
		current->Record(code, value);
	}

	void BeginModal() noexcept
	{
		modalStage = ++nextStage;
		wchar_t value[56]{};
		_snwprintf_s(value, _TRUNCATE, L"stage_id=%lu; parent_id=0", modalStage);
		Record(L"settings.modal_to_init.begin", value);
		modalAt = Now();
	}

	void Init() noexcept
	{
		if(!modalAt) return;
		const double elapsed = Elapsed(modalAt);
		Account(modalStage, elapsed);
		wchar_t value[88]{};
		_snwprintf_s(value, _TRUNCATE, L"stage_id=%lu; parent_id=0; duration_ms=%.3f", modalStage, elapsed);
		Record(L"settings.modal_to_init.end", value);
		modalAt = 0;
	}

	void Ready() noexcept
	{
		if(ready) return;
		const double total = Elapsed(openedAt);
		ready = true;
		wchar_t details[196]{};
		_snwprintf_s(details, _TRUNCATE, L"opening_ms=%.3f; unmeasured_ms=%.3f; slowest_stage_id=%lu; slowest_ms=%.3f",
			total, total > accounted ? total - accounted : 0.0, slowestStage, slowest);
		Record(L"settings.ready", details);
		if(total >= 2000.0) Record(L"settings.slow_open", details, true);
	}

	void Close(const wchar_t* result) noexcept
	{
		closed = true;
		wchar_t details[80]{};
		_snwprintf_s(details, _TRUNCATE, L"settings_result=%s; settings_measurement=%s", result, ready ? L"visible_ready" : L"incomplete");
		Record(L"settings.close", details);
	}

	class Stage
	{
		SettingsOpenTrace* trace = current;
		const wchar_t* name;
		unsigned long number = 0;
		unsigned long parent = 0;
		LONGLONG begin = 0;
	public:
		explicit Stage(const wchar_t* stage) noexcept : name(stage)
		{
			if(!trace) return;
			parent = trace->activeStage;
			number = trace->activeStage = ++trace->nextStage;
			wchar_t code[64]{}, value[80]{};
			_snwprintf_s(code, _TRUNCATE, L"%s.begin", name);
			_snwprintf_s(value, _TRUNCATE, L"stage_id=%lu; parent_id=%lu", number, parent);
			trace->Record(code, value);
			begin = Now();
		}

		~Stage() noexcept
		{
			if(!trace) return;
			const double elapsed = Elapsed();
			if(!parent) trace->Account(number, elapsed);
			trace->activeStage = parent;
			wchar_t code[64]{}, value[112]{};
			_snwprintf_s(code, _TRUNCATE, L"%s.end", name);
			_snwprintf_s(value, _TRUNCATE, L"stage_id=%lu; parent_id=%lu; duration_ms=%.3f", number, parent, elapsed);
			trace->Record(code, value);
		}

		Stage(const Stage&) = delete;
		Stage& operator=(const Stage&) = delete;

	private:
		double Elapsed() const noexcept { return trace->Elapsed(begin); }
	};
};
