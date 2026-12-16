#define  _POSIX_C_SOURCE  200809L
#include <stdlib.h>
#include <stdint.h>
#include <stdatomic.h>
#include <pthread.h>
#include <limits.h>
#include <pulse/simple.h>
#include <pulse/error.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>

static _Atomic int      done = 0;

static pa_simple       *audio = NULL;
static size_t           audio_channels = 0;
static size_t           audio_samples = 0;
static int32_t         *audio_buffer = NULL;    /* audio_buffer[audio_samples][audio_channels] */
static int32_t         *audio_min = NULL;       /* audio_min[audio_channels] */
static int32_t         *audio_max = NULL;       /* audio_max[audio_channels] */
static pthread_t        audio_thread;

static pthread_mutex_t  peak_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t   peak_update = PTHREAD_COND_INITIALIZER;
static float           *peak_amplitude = NULL;
/* Protected by peak_lock. Keep this as a flag, not an ever-growing counter. */
static int              peak_available = 0;

/* Caller must hold peak_lock and the worker must not be running. */
static void release_buffers_locked(void)
{
    free(audio_buffer);
    free(audio_min);
    free(audio_max);
    free(peak_amplitude);

    audio_buffer = NULL;
    audio_min = NULL;
    audio_max = NULL;
    peak_amplitude = NULL;
    audio_channels = 0;
    audio_samples = 0;
    peak_available = 0;
}

static void *worker(void *unused)
{
    (void)unused;  /* Silence warning about unused parameter. */

    while (!atomic_load_explicit(&done, memory_order_acquire)) {
        int  err = 0;

        if (pa_simple_read(audio, audio_buffer, audio_channels * audio_samples * sizeof audio_buffer[0], &err) < 0) {
            atomic_store_explicit(&done, -EIO, memory_order_release);
            break;
        }

        for (size_t c = 0; c < audio_channels; c++) {
            audio_min[c] = (int32_t)( 2147483647);
            audio_max[c] = (int32_t)(-2147483648);
        }

        int32_t *const  end = audio_buffer + audio_channels * audio_samples;
        int32_t        *ptr = audio_buffer;

        /* Min-max peak detect. */
        while (ptr < end) {
            for (size_t c = 0; c < audio_channels; c++) {
                const int32_t  s = *(ptr++);
                audio_min[c] = (audio_min[c] < s) ? audio_min[c] : s;
                audio_max[c] = (audio_max[c] > s) ? audio_max[c] : s;
            }
        }

        /* absolute values. */
        for (size_t c = 0; c < audio_channels; c++) {
            if (audio_min[c] == (int32_t)(-2147483648))
                audio_min[c] =  (int32_t)( 2147483647);
            else
            if (audio_min[c] < 0)
                audio_min[c] = -audio_min[c];
            else
                audio_min[c] = 0;

            if (audio_max[c] < 0)
                audio_max[c] = 0;
        }

        /* Update peak amplitudes. */
        pthread_mutex_lock(&peak_lock);
        if (peak_available) {
            for (size_t c = 0; c < audio_channels; c++) {
                const float  amplitude = (audio_max[c] > audio_min[c]) ? audio_max[c] / 2147483647.0f : audio_min[c] / 2147483647.0f;
                peak_amplitude[c] = (peak_amplitude[c] > amplitude) ? peak_amplitude[c] : amplitude;
            }
        } else {
            for (size_t c = 0; c < audio_channels; c++) {
                const float  amplitude = (audio_max[c] > audio_min[c]) ? audio_max[c] / 2147483647.0f : audio_min[c] / 2147483647.0f;
                peak_amplitude[c] = amplitude;
            }
        }
        peak_available = 1;
        pthread_cond_broadcast(&peak_update);
        pthread_mutex_unlock(&peak_lock);
    }

    /* Wake up all waiters on the peak update, too. */
    pthread_mutex_lock(&peak_lock);
    pthread_cond_broadcast(&peak_update);
    pthread_mutex_unlock(&peak_lock);
    return NULL;
}


const char *vu_error(int err)
{
    if (err < 0)
        return strerror(-err);
    else
    if (err > 0)
        return pa_strerror(err);
    else
        return "OK";
}

void vu_stop(void)
{
    if (audio) {
        int expected = 0;
        (void)atomic_compare_exchange_strong_explicit(
            &done, &expected, 1, memory_order_release, memory_order_relaxed);

        /* Wake vu_wait() immediately; the worker may still be in pa_simple_read(). */
        pthread_mutex_lock(&peak_lock);
        pthread_cond_broadcast(&peak_update);
        pthread_mutex_unlock(&peak_lock);

        pthread_join(audio_thread, NULL);
        pa_simple_free(audio);
        audio = NULL;
    }

    pthread_mutex_lock(&peak_lock);
    release_buffers_locked();
    pthread_cond_broadcast(&peak_update);
    pthread_mutex_unlock(&peak_lock);
}


void vu_wait(void)
{
    pthread_mutex_lock(&peak_lock);
    while (audio_channels > 0 && !peak_available &&
           !atomic_load_explicit(&done, memory_order_acquire))
        pthread_cond_wait(&peak_update, &peak_lock);

    pthread_mutex_unlock(&peak_lock);
}


int vu_peak_available(void)
{
    int available;

    pthread_mutex_lock(&peak_lock);
    available = peak_available;
    pthread_mutex_unlock(&peak_lock);
    return available;
}


int vu_peak(float *to, int num)
{
    pthread_mutex_lock(&peak_lock);
    if (!peak_amplitude || !peak_available || audio_channels < 1) {
        pthread_mutex_unlock(&peak_lock);
        return 0;
    }

    const int  have = (int)audio_channels;

    if (num > 0) {
        if (!to) {
            pthread_mutex_unlock(&peak_lock);
            return -EINVAL;
        }
        const int  cmax = (num < have) ? num : have;
        for (int c = 0; c < cmax; c++)
            to[c] = peak_amplitude[c];
    }

    peak_available = 0;
    pthread_mutex_unlock(&peak_lock);
    return have;
}


int vu_start(const char *server,
             const char *appname,
             const char *devname,
             const char *stream,
             int         channels,
             int         rate,
             int         samples)
{
    pa_sample_spec  samplespec;
    pa_buffer_attr  bufferspec;
    pthread_attr_t  attrs;
    int             err;

    if (!appname || !*appname || !stream || !*stream ||
        channels < 1  || channels > 128 || rate < 1 || rate > 1000000 || samples < 1 || samples > 1000000) {
        return -EINVAL;
    }

    /* Empty or "default" server maps to NULL. */
    if (server && (!*server || !strcmp(server, "default")))
        server = NULL;

    /* Empty or "default" devname maps to NULL. */
    if (devname && (!*devname || !strcmp(devname, "default")))
        devname = NULL;

    /* If already running, stop. */
    if (audio) {
        vu_stop();
    }

    atomic_store_explicit(&done, 0, memory_order_release);

    pthread_mutex_lock(&peak_lock);

    samplespec.format   = PA_SAMPLE_S32NE;
    samplespec.rate     = rate;
    samplespec.channels = channels;

    bufferspec.maxlength = (uint32_t)(-1);
    bufferspec.tlength   = (uint32_t)(-1);
    bufferspec.prebuf    = (uint32_t)(-1);
    bufferspec.minreq    = (uint32_t)(-1);
    bufferspec.fragsize  = (uint32_t)channels * (uint32_t)samples * (uint32_t)sizeof audio_buffer[0];

    err = PA_OK;
    audio = pa_simple_new(server, appname, PA_STREAM_RECORD, devname, stream, &samplespec, NULL, &bufferspec, &err);
    if (!audio) {
        pthread_mutex_unlock(&peak_lock);
        return err;
    }

    /* Allocate memory for the various buffers. */
    audio_buffer = calloc((size_t)channels * (size_t)samples, sizeof *audio_buffer);
    audio_min = malloc((size_t)channels * sizeof audio_min[0]);
    audio_max = malloc((size_t)channels * sizeof audio_max[0]);
    peak_amplitude = calloc((size_t)channels, sizeof *peak_amplitude);
    if (!audio_buffer || !audio_min || !audio_max || !peak_amplitude) {
        pa_simple_free(audio);
        audio = NULL;
        release_buffers_locked();
        pthread_mutex_unlock(&peak_lock);
        return -ENOMEM;
    }

    peak_available = 0;

    audio_channels = channels;
    audio_samples  = samples;

    err = pthread_attr_init(&attrs);
    if (err) {
        pa_simple_free(audio);
        audio = NULL;
        release_buffers_locked();
        pthread_mutex_unlock(&peak_lock);
        return -err;
    }

    err = pthread_attr_setstacksize(&attrs, 2 * PTHREAD_STACK_MIN);
    if (err) {
        pthread_attr_destroy(&attrs);
        pa_simple_free(audio);
        audio = NULL;
        release_buffers_locked();
        pthread_mutex_unlock(&peak_lock);
        return -err;
    }

    err = pthread_create(&audio_thread, &attrs, worker, NULL);
    pthread_attr_destroy(&attrs);
    if (err) {
        pa_simple_free(audio);
        audio = NULL;
        release_buffers_locked();
        pthread_mutex_unlock(&peak_lock);
        return -err;
    }

    pthread_mutex_unlock(&peak_lock);

    return 0;
}
