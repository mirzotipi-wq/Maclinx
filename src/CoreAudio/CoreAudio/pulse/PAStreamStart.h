// A stream may be deleted while its caller is waiting for the server. Keeping
// this completion token separate lets stop/failure wake that caller safely.
#ifndef DARLING_PA_STREAM_START_H
#define DARLING_PA_STREAM_START_H

#include <chrono>
#include <condition_variable>
#include <mutex>

class PAStreamStart
{
public:
	enum class Result { Pending, Ready, Failed };
	void complete(bool ready)
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		if (m_result != Result::Pending)
			return;
		m_result = ready ? Result::Ready : Result::Failed;
		m_condition.notify_all();
	}

	// Pending on return means the deadline expired without completion.
	// Never call this from the PulseAudio event queue: it delivers completion.
	Result wait(std::chrono::milliseconds timeout)
	{
		std::unique_lock<std::mutex> lock(m_mutex);
		m_condition.wait_for(lock, timeout, [&] { return m_result != Result::Pending; });
		return m_result;
	}

private:
	std::mutex m_mutex;
	std::condition_variable m_condition;
	Result m_result = Result::Pending;
};

#endif
