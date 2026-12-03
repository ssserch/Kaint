#pragma once

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <type_traits>
#include <vector>

namespace parallel {

// El hilo actual calcula en segundo plano (la vista previa de un efecto, aplicarlo): baja su
// prioridad por debajo de la de la interfaz, como Paint.NET con sus hilos de efectos, y los hilos
// que reparta parallelRows desde él también la bajan. Así, mientras se calcula un efecto lento
// (Contorno con mucho grosor...), los deslizadores y el lienzo siguen respondiendo.
void enterBackground();
bool inBackground();

// Un trabajo suelto en otro hilo (la vista previa de un efecto, aplicarlo, un retoque...), para no
// crear un std::thread cada vez y esperarlo con join: en Windows, al terminar un hilo que usó Qt
// (basta con convertir una QImage grande), Qt tarda en soltarlo, de 50 ms a más de un segundo, y
// la interfaz se quedaba congelada ese rato esperándolo (cada cambio de Contorno, por ejemplo).
// Los hilos de aquí no terminan nunca: se quedan dormidos esperando el siguiente trabajo.
class Task {
public:
    // Hasta que termine el trabajo.
    void wait();
    bool finished();

private:
    friend void finishTask(Task&);
    std::mutex m_mutex;
    std::condition_variable m_done;
    bool m_finished = false;
};

// 'background': con la prioridad baja de enterBackground (los efectos); si no, la normal.
std::shared_ptr<Task> post(std::function<void()> work, bool background);

} // namespace parallel

namespace parallel {

// Los hilos de trabajo son siempre los mismos (dos grupos: uno normal y otro con la prioridad baja
// de enterBackground). Antes cada llamada creaba y esperaba sus propios hilos, y en Windows crear
// un hilo cuesta bastante: con el lienzo (mezclar capas, pinceles...) eso pasaba en cada
// movimiento del ratón y daba tirones.
//
// work() se ejecuta en el hilo que llama y, a la vez, en hasta 'helpers' hilos del grupo; run
// vuelve cuando todos los que llegaron a empezar terminaron (los que lleguen tarde ya no la
// ejecutan). work() debe repartirse el trabajo él mismo (con un contador atómico).
void run(int helpers, void (*work)(void*), void* ctx);
// Estamos en uno de los hilos del grupo: lo que se reparta desde aquí se hace en este hilo (si no,
// esperaría a otros hilos del grupo que pueden estar ocupados esperando a su vez).
bool inWorker();

} // namespace parallel

// Reparte el rango [begin, end) en bloques de 'grain' filas entre todos los núcleos. fn(y0,
// y1) debe ser segura para ejecutarse en paralelo.
template <typename Fn>
void parallelRows(int begin, int end, Fn&& fn, int grain = 8)
{
    const int total = end - begin;
    if (total <= 0)
        return;
    const int hw = static_cast<int>(std::max(1u, std::thread::hardware_concurrency()));
    const int workers = std::min(hw, (total + grain - 1) / grain);
    if (workers <= 1 || parallel::inWorker()) {
        fn(begin, end);
        return;
    }

    struct Job {
        std::atomic<int> next;
        int end;
        int grain;
        std::remove_reference_t<Fn>* fn;
    } job{{begin}, end, grain, &fn};
    parallel::run(workers - 1, [](void* p) {
        Job& j = *static_cast<Job*>(p);
        for (;;) {
            const int y0 = j.next.fetch_add(j.grain);
            if (y0 >= j.end)
                break;
            (*j.fn)(y0, std::min(j.end, y0 + j.grain));
        }
    }, &job);
}
