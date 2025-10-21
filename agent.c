#include "agent.h"
#include "uitest.h"
#include "queue.h"
#include <libwebsockets.h>
#include <stdbool.h>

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

static bool processArguments(const int *argc, char *argv[]) {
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

static int callback_hid(struct lws *wsi, enum lws_callback_reasons reason, void *user, void *in, size_t len) {
    struct per_session_data *psd = (struct per_session_data *)user;

    switch (reason) {
        case LWS_CALLBACK_FILTER_PROTOCOL_CONNECTION: {
            AGENT_OHOS_LOG(LOG_DEBUG, "%s: LWS_CALLBACK_FILTER_PROTOCOL_CONNECTION", __func__);
            if (g_AgentConfig.token == NULL || g_AgentConfig.token[0] == '\0') {
                AGENT_OHOS_LOG(LOG_DEBUG, "AUTH: token not configured, authentication skipped");
                break;
            }

            // Read request path (bounded) and compare exactly to "/<token>" without constructing large temp buffers
            char uri[512] = {0};
            if (lws_hdr_copy(wsi, uri, sizeof(uri), WSI_TOKEN_GET_URI) <= 0) {
                lws_return_http_status(wsi, HTTP_STATUS_UNAUTHORIZED, "Unauthorized\n");
                return -1;
            }

            size_t token_len = strlen(g_AgentConfig.token);
            size_t uri_len = strlen(uri);
            // Must start with '/', have at least "/<token>"
            if (uri_len < (token_len + 1) || uri[0] != '/') {
                lws_return_http_status(wsi, HTTP_STATUS_UNAUTHORIZED, "Unauthorized\n");
                return -1;
            }

            // Token content must match exactly (no prefix-acceptance)
            if (memcmp(uri + 1, g_AgentConfig.token, token_len) != 0) {
                lws_return_http_status(wsi, HTTP_STATUS_UNAUTHORIZED, "Unauthorized\n");
                return -1;
            }

            // Ensure token is not a prefix of a longer path segment. After token must be end, '/' or '?' (query)
            char after = uri[1 + token_len];
            if (after != '\0' && after != '/' && after != '?') {
                lws_return_http_status(wsi, HTTP_STATUS_UNAUTHORIZED, "Unauthorized\n");
                return -1;
            }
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
