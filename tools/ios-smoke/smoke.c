#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <unistd.h>

#include "node_api.h"

int node_start(int argc, char *argv[]);

static napi_threadsafe_function g_to_js = NULL;
static int g_pongs = 0;

static void deliver(napi_env env, napi_value listener, void *context, void *data) {
    (void)context;
    if (env != NULL && listener != NULL && data != NULL) {
        napi_value undefined, argument;
        napi_get_undefined(env, &undefined);
        if (napi_create_string_utf8(env, (const char *)data, NAPI_AUTO_LENGTH, &argument) == napi_ok) {
            napi_call_function(env, undefined, listener, 1, &argument, NULL);
        }
    }
    free(data);
}

static void *pinger(void *arg) {
    (void)arg;
    for (int i = 1; i <= 3; i++) {
        char message[16];
        usleep(20000);
        snprintf(message, sizeof message, "ping%d", i);
        char *copy = strdup(message);
        if (napi_call_threadsafe_function(g_to_js, copy, napi_tsfn_blocking) != napi_ok) free(copy);
    }
    napi_release_threadsafe_function(g_to_js, napi_tsfn_release);
    return NULL;
}

static napi_value send_message(napi_env env, napi_callback_info info) {
    size_t argc = 1, length = 0;
    napi_value argv[1];
    char message[64];
    if (napi_get_cb_info(env, info, &argc, argv, NULL, NULL) != napi_ok || argc < 1) return NULL;
    if (napi_get_value_string_utf8(env, argv[0], message, sizeof message, &length) != napi_ok) return NULL;
    if (strncmp(message, "pong", 4) == 0) g_pongs++;
    return NULL;
}

static napi_value register_listener(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1], name;
    pthread_t thread;
    if (napi_get_cb_info(env, info, &argc, argv, NULL, NULL) != napi_ok || argc < 1 || g_to_js != NULL) return NULL;
    napi_create_string_utf8(env, "smoke_bridge", NAPI_AUTO_LENGTH, &name);
    if (napi_create_threadsafe_function(env, argv[0], NULL, name, 0, 1, NULL, NULL, NULL, deliver, &g_to_js) != napi_ok) {
        return NULL;
    }
    if (pthread_create(&thread, NULL, pinger, NULL) == 0) pthread_detach(thread);
    return NULL;
}

static napi_value init(napi_env env, napi_value exports) {
    napi_property_descriptor properties[] = {
        {"send", NULL, send_message, NULL, NULL, NULL, napi_default, NULL},
        {"registerListener", NULL, register_listener, NULL, NULL, NULL, napi_default, NULL},
    };
    napi_define_properties(env, exports, 2, properties);
    return exports;
}

static napi_module smoke_module = {NAPI_MODULE_VERSION, 0x02, NULL, init, "smoke_bridge", NULL, {0}};

__attribute__((constructor)) static void register_smoke_module(void) {
    napi_module_register(&smoke_module);
}

int main(int argc, char *argv[]) {
    struct timeval now;
    struct kinfo_proc proc;
    size_t size = sizeof proc;
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, getpid()};
    gettimeofday(&now, NULL);
    if (sysctl(mib, 4, &proc, &size, NULL, 0) == 0) {
        struct timeval start = proc.kp_proc.p_starttime;
        printf("smoke: premain_ms %.1f\n", (now.tv_sec - start.tv_sec) * 1e3 + (now.tv_usec - start.tv_usec) / 1e3);
        fflush(stdout);
    }
    int rc = node_start(argc, argv);
    printf("smoke: node_rc %d pongs %d\n", rc, g_pongs);
    fflush(stdout);
    return rc == 0 && g_pongs == 3 ? 0 : 1;
}
