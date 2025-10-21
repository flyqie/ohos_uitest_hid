#include "agent.h"
#include "uitest.h"
#include "queue.h"
#include <libwebsockets.h>

struct UiTestPort g_UiTestPort;
struct LowLevelFunctions g_LowLevelFunctions;
struct lws_context *g_lwsContext = NULL;
Queue *g_MsgQueue = NULL;
AgentConfig g_AgentConfig = {};
static bool lwsRun = 0;

void AGENT_OHOS_LOG(LogLevel level, const char* fmt, ...) {
    // 如果是调试日志且开启了调试模式, 则提升为信息日志
    // DEBUG日志在正常设备通过OH_LOG_Print打印并查看略显复杂
    if (level == LOG_DEBUG) {
        if (g_AgentConfig.agent_debug) {
            level = LOG_INFO;
        } else {
            return;
        }
    }

    char buffer[4096];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);

    OH_LOG_Print(LOG_APP, level, 0, "UiTestKit_Agent", "%{public}s", buffer);
}

static int processArguments(const int *argc, char *argv[]) {
    if (!argc) {
        return true;
    }

    for (int i = 1; i < *argc;) {
        if (strcmp(argv[i], "-agentdebug") == 0) {
            AGENT_OHOS_LOG(LOG_INFO, "%s: -agentdebug", __func__);
            g_AgentConfig.agent_debug = 1;
        } else if (strcmp(argv[i], "-token") == 0) {
            AGENT_OHOS_LOG(LOG_INFO, "%s: -token", __func__);
            if (i + 1 >= *argc) {
                return false;
            }
            g_AgentConfig.token = strdup(argv[++i]);
        } else if (strcmp(argv[i], "-port") == 0) {
            AGENT_OHOS_LOG(LOG_INFO, "%s: -port", __func__);
            if (i + 1 >= *argc) {
                return false;
            }
            char *endp = NULL;
            long v = strtol(argv[++i], &endp, 10);
            if (endp == argv[i] || *endp != '\0' || v <= 0 || v > 65535) {
                AGENT_OHOS_LOG(LOG_ERROR, "%s: invalid -port value: %s", __func__, argv[i]);
                return false;
            }
            g_AgentConfig.port = (int)v;
        } else {
            // 未知参数, 不处理
        }
        i++;
    }

    return true;
}

static void msg_handler(struct lws *wsi, struct per_session_data *psd, void *in_buf, size_t len) {
    yyjson_doc *in_doc = yyjson_read((char*) in_buf, len, 0);
    if (!in_doc) {
        AGENT_OHOS_LOG(LOG_ERROR, "%s: yyjson_read failed", __func__);
        return;
    }
    yyjson_val *in_root = yyjson_doc_get_root(in_doc);

    yyjson_val *cmd_item = yyjson_obj_get(in_root, "cmd");
    if (!yyjson_is_str(cmd_item)) {
        AGENT_OHOS_LOG(LOG_ERROR, "%s: cmd not found", __func__);
        yyjson_doc_free(in_doc);
        return;
    }
    const char* cmd = yyjson_get_str(cmd_item);

    if (!strcmp(cmd, "exit")) {
        AGENT_OHOS_LOG(LOG_INFO, "%s: exit command received", __func__);
        queue_stop(g_MsgQueue);
        lwsRun = false;
    } else if (!strcmp(cmd, "screen_size")) {
        AGENT_OHOS_LOG(LOG_DEBUG, "%s: screen_size command received", __func__);
        int width = UiTest_getScreenWidth();
        int height = UiTest_getScreenHeight();

        yyjson_mut_doc *out_doc = yyjson_mut_doc_new(NULL);
        yyjson_mut_val *out_root = yyjson_mut_obj(out_doc);
        yyjson_mut_obj_add_str(out_doc, out_root, "cmd", "screen_size");
        yyjson_mut_obj_add_int(out_doc, out_root, "width", width);
        yyjson_mut_obj_add_int(out_doc, out_root, "height", height);
        yyjson_mut_doc_set_root(out_doc, out_root);
        size_t out_len = 0;
        yyjson_write_err out_err;
        char *out_str = yyjson_mut_write_opts(out_doc, 0, NULL, &out_len, &out_err);
        if (!out_str) {
            AGENT_OHOS_LOG(LOG_ERROR, "%s: write failed: %s (code %d)", __func__, out_err.msg, out_err.code);
            yyjson_doc_free(in_doc);
            yyjson_mut_doc_free(out_doc);
            return;
        }
        unsigned char *out_buf = (unsigned char *)malloc(LWS_PRE + out_len);
        memcpy(&out_buf[LWS_PRE], (unsigned char *)out_str, out_len);
        lws_write(wsi, &out_buf[LWS_PRE], out_len, LWS_WRITE_TEXT);
        free(out_buf);
        free(out_str);
        yyjson_mut_doc_free(out_doc);
    }else if (!strcmp(cmd, "inject_ptr")) {
        AGENT_OHOS_LOG(LOG_DEBUG, "%s: inject_ptr command received", __func__);
        yyjson_val *stage_item = yyjson_obj_get(in_root, "stage");
        yyjson_val *x_item = yyjson_obj_get(in_root, "x");
        yyjson_val *y_item = yyjson_obj_get(in_root, "y");
        if (!yyjson_is_int(stage_item) || !yyjson_is_int(x_item) || !yyjson_is_int(y_item)) {
            AGENT_OHOS_LOG(LOG_ERROR, "%s: invalid inject_ptr parameters", __func__);
            yyjson_doc_free(in_doc);
            return;
        }
        InjectionEvent *q_val = malloc(sizeof(InjectionEvent));
        q_val->type = InjectionType_PTR;
        q_val->stage = (enum ActionStage)yyjson_get_int(stage_item);
        q_val->x = yyjson_get_int(x_item);
        q_val->y = yyjson_get_int(y_item);
        queue_push(g_MsgQueue, q_val);
    } else {
        AGENT_OHOS_LOG(LOG_ERROR, "%s: unknown command: %s", __func__, cmd);
    }
    yyjson_doc_free(in_doc);
}

// Minimal URL decode for query component: decodes %XX and '+' -> ' '
static void url_decode_inplace(char *s) {
    char *src = s, *dst = s;
    while (*src) {
        if (*src == '%' && src[1] && src[2]) {
            unsigned char hi = (unsigned char)src[1];
            unsigned char lo = (unsigned char)src[2];
            int v = 0;
            if (hi >= '0' && hi <= '9') v = (hi - '0') << 4;
            else if (hi >= 'A' && hi <= 'F') v = (hi - 'A' + 10) << 4;
            else if (hi >= 'a' && hi <= 'f') v = (hi - 'a' + 10) << 4;
            else { *dst++ = *src++; continue; }
            if (lo >= '0' && lo <= '9') v |= (lo - '0');
            else if (lo >= 'A' && lo <= 'F') v |= (lo - 'A' + 10);
            else if (lo >= 'a' && lo <= 'f') v |= (lo - 'a' + 10);
            else { *dst++ = *src++; continue; }
            *dst++ = (char)v;
            src += 3;
        } else if (*src == '+') {
            *dst++ = ' ';
            src++;
        } else {
            *dst++ = *src++;
        }
    }
    *dst = '\0';
}

static int callback_hid(struct lws *wsi, enum lws_callback_reasons reason, void *user, void *in, size_t len) {
    struct per_session_data *psd = (struct per_session_data *)user;

    switch (reason) {
        case LWS_CALLBACK_FILTER_HTTP_CONNECTION: {
            AGENT_OHOS_LOG(LOG_DEBUG, "%s: LWS_CALLBACK_FILTER_HTTP_CONNECTION", __func__);
            if (g_AgentConfig.token != NULL && strlen(g_AgentConfig.token) > 0) {
                bool authed = false;

                // 1) Try Authorization: Bearer <token>
                if (lws_hdr_total_length(wsi, WSI_TOKEN_HTTP_AUTHORIZATION) > 0) {
                    char auth[256] = {0};
                    int n = lws_hdr_copy(wsi, auth, sizeof(auth), WSI_TOKEN_HTTP_AUTHORIZATION);
                    if (n > 0 && strncmp(auth, "Bearer ", 7) == 0) {
                        const char *token = auth + 7;
                        if (strcmp(token, g_AgentConfig.token) == 0) {
                            authed = true;
                        }
                    }
                }

                // 2) Fallback: check query string ?token=...
                if (!authed) {
                    char uri[512] = {0};
                    if (lws_hdr_total_length(wsi, WSI_TOKEN_GET_URI) > 0) {
                        int m = lws_hdr_copy(wsi, uri, sizeof(uri), WSI_TOKEN_GET_URI);
                        if (m > 0) {
                            const char *q = strchr(uri, '?');
                            if (q) {
                                q++;
                                const char *p = q;
                                while (p && *p) {
                                    const char *amp = strchr(p, '&');
                                    size_t seglen = amp ? (size_t)(amp - p) : strlen(p);
                                    if (seglen >= 6 && strncmp(p, "token=", 6) == 0) {
                                        const char *val = p + 6;
                                        size_t vallen = seglen - 6;
                                        char tbuf[256] = {0};
                                        if (vallen >= sizeof(tbuf)) vallen = sizeof(tbuf) - 1;
                                        memcpy(tbuf, val, vallen);
                                        tbuf[vallen] = '\0';
                                        url_decode_inplace(tbuf);
                                        if (strcmp(tbuf, g_AgentConfig.token) == 0) {
                                            authed = true;
                                            break;
                                        }
                                    }
                                    p = amp ? amp + 1 : NULL;
                                }
                            }
                        }
                    }
                }

                if (!authed) {
                    lws_return_http_status(wsi, HTTP_STATUS_UNAUTHORIZED, NULL);
                    return -1;
                }
            }
            return 0;
        }
        case LWS_CALLBACK_ESTABLISHED: {
            AGENT_OHOS_LOG(LOG_DEBUG, "%s: LWS_CALLBACK_ESTABLISHED", __func__);
            break;
        }
        case LWS_CALLBACK_RECEIVE: {
            AGENT_OHOS_LOG(LOG_DEBUG, "%s: LWS_CALLBACK_RECEIVE", __func__);
            msg_handler(wsi, psd, in, len);
            break;
        }
        case LWS_CALLBACK_CLOSED: {
            AGENT_OHOS_LOG(LOG_DEBUG, "%s: LWS_CALLBACK_CLOSED", __func__);
            break;
        }
        default: {
            break;
        }
    }

    return 0;
}

static const struct lws_protocols protocols[] = {
    {
        "hid-protocol",
        callback_hid,
        sizeof(struct per_session_data),
        1024,
    },
    { NULL, NULL, 0, 0 } // terminator
};

// 入口函数
RetCode UiTestExtension_OnInit(struct UiTestPort port, size_t argc, char **argv) {
    AGENT_OHOS_LOG(LOG_INFO, "%s: Hi~", __func__);
    g_UiTestPort = port;
    port.initLowLevelFunctions(&g_LowLevelFunctions);
    int _argc = (int)argc;
    if (processArguments(&_argc, argv) == false) {
        AGENT_OHOS_LOG(LOG_FATAL, "%s: Process Arguments Failed", __func__);
        return RETCODE_FAIL;
    }
    if (g_AgentConfig.port == 0) {
        g_AgentConfig.port = 9000;
    }
    AGENT_OHOS_LOG(LOG_INFO, "%s: Port = %d", __func__, g_AgentConfig.port);

    struct lws_context_creation_info info = {0};
    info.port = g_AgentConfig.port; // respect configured port
    info.protocols = protocols;
    info.options = LWS_SERVER_OPTION_HTTP_HEADERS_SECURITY_BEST_PRACTICES_ENFORCE;
    g_lwsContext = lws_create_context(&info);
    if (!g_lwsContext) {
        AGENT_OHOS_LOG(LOG_FATAL, "%s: lws_create_context failed", __func__);
        return RETCODE_FAIL;
    }
    lwsRun = true;

    g_MsgQueue = queue_create();
    if (!g_MsgQueue) {
        AGENT_OHOS_LOG(LOG_FATAL, "%s: queue_create failed", __func__);
        lws_context_destroy(g_lwsContext);
        return RETCODE_FAIL;
    }

    AGENT_OHOS_LOG(LOG_INFO, "%s: Bye~", __func__);
    return RETCODE_SUCCESS;
}

// 执行函数
RetCode UiTestExtension_OnRun() {
    AGENT_OHOS_LOG(LOG_INFO, "%s: Hi~", __func__);
    pthread_t uitest_cons;
    pthread_create(&uitest_cons, NULL, UiTest_InjectionConsumer, g_MsgQueue);
    while (lwsRun) {
        lws_service(g_lwsContext, 1000);
    }
    queue_destroy(g_MsgQueue);
    sleep(2);
    lws_context_destroy(g_lwsContext);
    AGENT_OHOS_LOG(LOG_INFO, "%s: Bye~", __func__);
    return RETCODE_SUCCESS;
}
