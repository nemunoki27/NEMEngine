#include "Log.h"
#include <Engine/Core/Foundation/Utility/Algorithm/Algorithm.h>
#include <array>
#include <fstream>
#include <cstdio>
#if defined(_MSC_VER)
#include <spdlog/sinks/base_sink.h>
#include <windows.h>
#endif

using namespace Engine;

namespace {
	constexpr std::array<std::string_view, static_cast<std::size_t>(LogType::Count)> kLoggerNames{
		"engine",
		"game"
	};
	constexpr std::array<std::string_view, static_cast<std::size_t>(LogType::Count)> kFileNames{
		"engine.log",
		"gameLogic.log"
	};
#if defined(_MSC_VER)
	class Utf8DebugSink final :
		public spdlog::sinks::base_sink<std::mutex> {
	protected:
		void sink_it_(const spdlog::details::log_msg& msg) override {

			// Visual Studioの出力ウィンドウへUTF-16で渡し、日本語ログの文字化けを避ける
			spdlog::memory_buf_t formatted;
			formatter_->format(msg, formatted);

			std::string text(formatted.data(), formatted.size());
			std::wstring wide = Algorithm::ConvertString(text);
			if (!wide.empty()) {
				::OutputDebugStringW(wide.c_str());
			}
		}

		void flush_() override {
		}
	};

	bool HasDebugSink(const std::shared_ptr<spdlog::logger>& logger) {
		if (!logger) return false;

		for (const auto& sink : logger->sinks()) {
			if (dynamic_cast<Utf8DebugSink*>(sink.get()) != nullptr) {
				return true;
			}
		}
		return false;
	}
#endif
}

void Logger::CreateLogFiles(const std::filesystem::path& logDir, bool truncate) {

	std::scoped_lock lock(mutex_);
	finalized_ = false;
	CreateLogFilesLocked(logDir, truncate);
}

void Logger::CreateLogFilesLocked(const std::filesystem::path& logDir, bool truncate) {

	if (initialized_ && (!logDir_.empty() || logDir.empty())) return;

#if defined(_MSC_VER)
	// Windowsコンソール側もUTF-8に揃え、stdoutログの文字化けを避ける
	::SetConsoleOutputCP(CP_UTF8);
	::SetConsoleCP(CP_UTF8);
#endif

	logDir_ = logDir;
	if (!logDir_.empty()) {
		std::error_code ec;
		std::filesystem::create_directories(logDir_, ec);
	}

	loggers_.clear();
	loggers_.resize(static_cast<std::size_t>(LogType::Count));

	for (std::size_t i = 0; i < loggers_.size(); ++i) {
		const auto type = static_cast<LogType>(i);
		const auto loggerName = std::string(TypeToLoggerName(type));
		const auto filePath = (logDir_ / std::string(TypeToFileName(type))).string();

		spdlog::drop(loggerName);

		try {
			std::vector<spdlog::sink_ptr> sinks;

			// 例: Engineだけconsole + msvc、GameLogicはファイルのみ
			const bool withConsole = (type == LogType::Engine);

			if (withConsole) {
				sinks.push_back(std::make_shared<spdlog::sinks::stdout_color_sink_mt>());
			}

			// プロジェクトの保存先が確定する前は作業フォルダーにファイルを作らない
			if (!logDir_.empty()) {
				auto file = std::make_shared<spdlog::sinks::basic_file_sink_mt>(filePath, truncate);
				file->set_pattern("[%H:%M:%S.%e] [%n] %v");
				for (const auto& entry : recentLogs_) {
					if (entry.type == type) {
						file->log(spdlog::details::log_msg(loggerName, entry.level, entry.message));
					}
				}
				sinks.push_back(std::move(file));
			}

#if defined(_MSC_VER)
			if (withConsole) {
				sinks.push_back(std::make_shared<Utf8DebugSink>());
			}
#endif

			auto lg = std::make_shared<spdlog::logger>(loggerName, sinks.begin(), sinks.end());
			lg->set_level(spdlog::level::trace);
			lg->flush_on(spdlog::level::err);
			lg->set_pattern("[%H:%M:%S.%e] [%n] %v");

			spdlog::register_logger(lg);
			loggers_[i] = std::move(lg);
		}
		catch (const spdlog::spdlog_ex& error) {
			// Loggerを再入せず標準エラーへ作成失敗を残す
			std::fprintf(stderr, "Logger initialization failed: %s\n", error.what());
			loggers_[i].reset();
		}
	}

	if (loggers_[static_cast<std::size_t>(LogType::Engine)]) {
		spdlog::set_default_logger(loggers_[static_cast<std::size_t>(LogType::Engine)]);
	}

	initialized_ = true;
}

void Logger::Finalize() {

	std::scoped_lock lock(mutex_);
	finalized_ = true;
	if (!initialized_) return;

	for (std::size_t i = 0; i < loggers_.size(); ++i) {
		if (loggers_[i]) loggers_[i]->flush();
		spdlog::drop(std::string(TypeToLoggerName(static_cast<LogType>(i))));
	}

	loggers_.clear();
	recentLogs_.clear();
	nextLogSequence_ = 0;
	++recentLogRevision_;
	initialized_ = false;
	logDir_.clear();
}

void Logger::EnsureInitialized() {
	// 終了後の出力要求ではファイルを作り直さない
	std::scoped_lock lock(mutex_);
	if (!initialized_ && !finalized_) {
		CreateLogFilesLocked({}, true);
	}
}

std::string_view Logger::TypeToFileName(LogType type) {
	const std::size_t index = static_cast<std::size_t>(type);
	return index < kFileNames.size() ? kFileNames[index] : "unknown.log";
}
std::string_view Logger::TypeToLoggerName(LogType type) {
	const std::size_t index = static_cast<std::size_t>(type);
	return index < kLoggerNames.size() ? kLoggerNames[index] : "unknown";
}

void Logger::Output(LogType type, std::string_view message, spdlog::level::level_enum level) {
	EnsureInitialized();
	auto lg = AppendRecentLog(type, level, message);
	if (!lg) return;
	lg->log(level, "{}", message);
}

void Logger::BlankLine(LogType type, std::uint32_t lines) {
	EnsureInitialized();
	auto lg = Get(type);

	std::scoped_lock lock(mutex_);

	if (!initialized_ || !lg) return;

	// ファイル側へ「何も付かない空行」を直接追記
	if (!logDir_.empty()) {
		std::ofstream ofs(logDir_ / std::string(TypeToFileName(type)), std::ios::out | std::ios::app);
		if (ofs.is_open()) {
			for (std::uint32_t i = 0; i < lines; ++i) {
				ofs << '\n';
			}
			ofs.flush();
		}
	}

#if defined(_MSC_VER)
	// Visual Studio出力ウィンドウにも空行を出す
	if (HasDebugSink(lg)) {
		for (std::uint32_t i = 0; i < lines; ++i) {
			::OutputDebugStringW(L"\r\n");
		}
	}
#endif
}

void Engine::Logger::DrawLine(LogType type, std::uint32_t length, char ch) {

	EnsureInitialized();
	auto lg = Get(type);
	if (!lg) return;
	lg->log(spdlog::level::info, std::string(length, ch));
}

void Engine::Logger::BeginSection(LogType type) {

	DrawLine(type);
}

void Engine::Logger::EndSection(LogType type) {

	DrawLine(type);
}

void Logger::Flush(LogType type) {
	EnsureInitialized();
	auto lg = Get(type);
	if (!lg) return;
	lg->flush();
}

void Logger::FlushAll() {
	EnsureInitialized();
	// 終了処理による配列解放から各Loggerを保持する
	std::vector<std::shared_ptr<spdlog::logger>> loggers;
	{
		std::scoped_lock lock(mutex_);
		loggers = loggers_;
	}
	for (auto& logger : loggers) if (logger) logger->flush();
}

std::vector<Logger::LogEntry> Logger::GetRecentLogs(LogType type) {

	std::scoped_lock lock(mutex_);
	std::vector<LogEntry> result;
	for (const auto& entry : recentLogs_) {
		if (entry.type == type) result.push_back(entry);
	}
	return result;
}

std::vector<Logger::LogEntry> Logger::GetRecentLogs() {

	std::scoped_lock lock(mutex_);
	return { recentLogs_.begin(), recentLogs_.end() };
}

bool Logger::RefreshRecentLogs(uint64_t& revision, std::vector<LogEntry>& entries) {

	std::scoped_lock lock(mutex_);
	if (revision == recentLogRevision_) {
		return false;
	}
	entries.assign(recentLogs_.begin(), recentLogs_.end());
	revision = recentLogRevision_;
	return true;
}

void Logger::SetRecentLogLimit(std::size_t limit) {

	std::scoped_lock lock(mutex_);
	recentLogLimit_ = limit == 0 ? 1 : limit;
	if (recentLogLimit_ < recentLogs_.size()) {
		++recentLogRevision_;
	}
	while (recentLogLimit_ < recentLogs_.size()) {
		recentLogs_.pop_front();
	}
}

std::size_t Logger::GetRecentLogLimit() {

	std::scoped_lock lock(mutex_);
	return recentLogLimit_;
}

std::shared_ptr<spdlog::logger> Logger::AppendRecentLog(LogType type, spdlog::level::level_enum level, std::string_view message) {

	std::scoped_lock lock(mutex_);
	const auto index = static_cast<std::size_t>(type);
	if (index >= loggers_.size() || !loggers_[index]) return nullptr;
	recentLogs_.push_back(LogEntry{ level, std::string(message), type, nextLogSequence_++ });
	++recentLogRevision_;
	while (recentLogLimit_ < recentLogs_.size()) {
		recentLogs_.pop_front();
	}
	return loggers_[index];
}

//==================== ScopedOutput ====================

Logger::ScopedOutput::ScopedOutput(LogType type, std::string label)
	: type_(type), label_(std::move(label)), start_(Clock::now()) {
}

Logger::ScopedOutput::~ScopedOutput() noexcept {
	Finish();
}

void Logger::ScopedOutput::Finish() noexcept {
	if (!active_) return;
	active_ = false;

	try {
		using namespace std::chrono;
		const auto us = duration_cast<microseconds>(Clock::now() - start_).count();
		const double ms = static_cast<double>(us) / 1000.0;
		Logger::Output(type_, spdlog::level::info, "[計測] {} : {:.3f} ms", label_, ms);
	}
	catch (...) {
	}
}

Logger::ScopedOutput::ScopedOutput(ScopedOutput&& other) noexcept
	: type_(other.type_),
	label_(std::move(other.label_)),
	start_(other.start_),
	active_(other.active_) {
	other.active_ = false;
}

Logger::ScopedOutput& Logger::ScopedOutput::operator=(ScopedOutput&& other) noexcept {
	if (this == &other) return *this;
	Finish();
	type_ = other.type_;
	label_ = std::move(other.label_);
	start_ = other.start_;
	active_ = other.active_;
	other.active_ = false;
	return *this;
}

//============================================================================
//	Log classMethods
//============================================================================

namespace Engine {

	std::shared_ptr<spdlog::logger> Logger::Get(LogType type) {

		// 取得したLoggerの寿命を呼出し側でも保持する
		std::scoped_lock lock(mutex_);
		const std::size_t index = static_cast<std::size_t>(type);
		return index < loggers_.size() ? loggers_[index] : nullptr;
	}
}
