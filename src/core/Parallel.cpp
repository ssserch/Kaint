#include "core/Parallel.h"

#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>

#ifdef _WIN32
#include <windows.h>
#elif defined(__linux__)
#include <cerrno>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace parallel {

namespace {
thread_local bool g_background = false;
thread_local bool g_worker = false;

// Lo que comparten el hilo que llama a run() y los ayudantes: los que lleguen después de que el
// que llama terminó ('closed') no tocan 'work' (sus datos ya no existen).
struct Call {
    void (*work)(void*) = nullptr;
    void* ctx = nullptr;
    std::mutex mutex;
    std::condition_variable done;
    int active = 0;
    bool closed = false;
};

class Pool {
public:
    explicit Pool(bool background)
        : m_background(background)
    {
    }

    void post(const std::shared_ptr<Call>& call, int helpers)
    {
        {
            std::lock_guard lock(m_mutex);
            startThreads(helpers);
            for (int i = 0; i < helpers; ++i)
                m_queue.push_back(call);
        }
        if (helpers == 1)
            m_wake.notify_one();
        else
            m_wake.notify_all();
    }

private:
    // Los hilos se crean la primera vez que hacen falta y no terminan nunca (se quedan dormidos).
    void startThreads(int wanted)
    {
        while (int(m_threads.size()) < wanted) {
            m_threads.emplace_back([this] { loop(); });
            m_threads.back().detach();
        }
    }

    void loop()
    {
        g_worker = true;
        if (m_background)
            enterBackground();
        for (;;) {
            std::shared_ptr<Call> call;
            {
                std::unique_lock lock(m_mutex);
                m_wake.wait(lock, [this] { return !m_queue.empty(); });
                call = std::move(m_queue.front());
                m_queue.pop_front();
            }
            {
                std::lock_guard lock(call->mutex);
                if (call->closed)
                    continue;
                ++call->active;
            }
            call->work(call->ctx);
            {
                std::lock_guard lock(call->mutex);
                if (--call->active == 0 && call->closed)
                    call->done.notify_all();
            }
        }
    }

    bool m_background;
    std::mutex m_mutex;
    std::condition_variable m_wake;
    std::deque<std::shared_ptr<Call>> m_queue;
    std::vector<std::thread> m_threads;
};

Pool& pool(bool background)
{
    // (Nunca se destruyen: sus hilos siguen vivos hasta que termina el programa.)
    static Pool* normal = new Pool(false);
    static Pool* low = new Pool(true);
    return background ? *low : *normal;
}
} // namespace

void run(int helpers, void (*work)(void*), void* ctx)
{
    if (helpers <= 0 || g_worker) {
        work(ctx);
        return;
    }
    auto call = std::make_shared<Call>();
    call->work = work;
    call->ctx = ctx;
    pool(g_background).post(call, helpers);
    work(ctx);
    std::unique_lock lock(call->mutex);
    call->closed = true;
    call->done.wait(lock, [&] { return call->active == 0; });
}

bool inWorker()
{
    return g_worker;
}

void enterBackground()
{
    if (g_background)
        return;
    g_background = true;
#ifdef _WIN32
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#elif defined(__linux__)
    // En Linux cada hilo tiene su propio «nice»: unos puntos más que el proceso (subirlo no
    // necesita permisos; los hilos de cálculo terminan al acabar, así que no hace falta bajarlo).
    const pid_t tid = pid_t(syscall(SYS_gettid));
    errno = 0;
    const int nice = getpriority(PRIO_PROCESS, id_t(tid));
    if (errno == 0)
        setpriority(PRIO_PROCESS, id_t(tid), std::min(19, nice + 5));
#endif
}

bool inBackground()
{
    return g_background;
}

void Task::wait()
{
    std::unique_lock lock(m_mutex);
    m_done.wait(lock, [this] { return m_finished; });
}

bool Task::finished()
{
    std::lock_guard lock(m_mutex);
    return m_finished;
}

void finishTask(Task& task)
{
    {
        std::lock_guard lock(task.m_mutex);
        task.m_finished = true;
    }
    task.m_done.notify_all();
}

namespace {
// Los hilos de post(): se crean cuando todos los que hay están ocupados y no terminan nunca.
class Runner {
public:
    explicit Runner(bool background)
        : m_background(background)
    {
    }

    void post(std::function<void()> work, std::shared_ptr<Task> task)
    {
        {
            std::lock_guard lock(m_mutex);
            m_queue.push_back({std::move(work), std::move(task)});
            if (m_idle == 0)
                std::thread([this] { loop(); }).detach();
        }
        m_wake.notify_one();
    }

private:
    struct Job {
        std::function<void()> work;
        std::shared_ptr<Task> task;
    };

    void loop()
    {
        if (m_background)
            enterBackground();
        for (;;) {
            Job job;
            {
                std::unique_lock lock(m_mutex);
                ++m_idle;
                m_wake.wait(lock, [this] { return !m_queue.empty(); });
                --m_idle;
                job = std::move(m_queue.front());
                m_queue.pop_front();
            }
            try {
                job.work();
            } catch (...) {
            }
            // (Lo que capturaba el trabajo se suelta antes de avisar: quien espera puede contar con ello.)
            job.work = nullptr;
            finishTask(*job.task);
        }
    }

    bool m_background;
    std::mutex m_mutex;
    std::condition_variable m_wake;
    std::deque<Job> m_queue;
    int m_idle = 0;
};
} // namespace

std::shared_ptr<Task> post(std::function<void()> work, bool background)
{
    static Runner* normal = new Runner(false);
    static Runner* low = new Runner(true);
    auto task = std::make_shared<Task>();
    (background ? low : normal)->post(std::move(work), task);
    return task;
}

} // namespace parallel
