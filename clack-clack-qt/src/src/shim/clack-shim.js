// Clack Clack 的 Tauri 运行时垫片。
//
// 前端只依赖 window.__TAURI_INTERNALS__ 的三个成员与
// window.__TAURI_EVENT_PLUGIN_INTERNALS__.unregisterListener，另有
// plugin:event|* 与 22 个自定义 command 走 invoke。本文件用 QWebChannel
// 把它们接到 C++ 的 clackBridge 对象上。
//
// 注入顺序：qwebchannel.js 先于本文件注入（同为 DocumentCreation）。
(function () {
    "use strict";

    var callbacks = new Map(); // transformCallback id -> { fn, once }
    var handlerInfo = new Map(); // handler id -> { event, eventId }
    var listeners = new Map(); // eventId -> { event, handler }
    var requests = new Map(); // requestId -> { resolve, reject, command, args }
    var pending = []; // channel 未就绪时排队
    var nextCallbackId = 1;
    var nextRequestId = 1;
    var bridge = null;
    // 注入脚本会在本文件之前设置该值；缺省为主窗口。
    var windowLabel = window.__clackWindowLabel || "main";

    function parseJson(text) {
        if (text === undefined || text === null || text === "") {
            return null;
        }
        try {
            return JSON.parse(text);
        } catch (e) {
            return text;
        }
    }

    function onReply(requestId, resultJson, errorJson) {
        var req = requests.get(requestId);
        if (!req) {
            return;
        }
        requests.delete(requestId);

        if (errorJson !== undefined && errorJson !== null && errorJson !== "") {
            req.reject(new Error(errorJson));
            return;
        }

        var value = parseJson(resultJson);

        if (req.command === "plugin:event|listen" && req.args && typeof req.args.handler === "number") {
            var eventId = typeof value === "number" ? value : 0;
            listeners.set(eventId, { event: req.args.event, handler: req.args.handler });
            handlerInfo.set(req.args.handler, { event: req.args.event, eventId: eventId });
        } else if (req.command === "plugin:event|unlisten" && req.args && req.args.eventId !== undefined) {
            var gone = listeners.get(req.args.eventId);
            if (gone) {
                handlerInfo.delete(gone.handler);
                listeners.delete(req.args.eventId);
            }
        }

        req.resolve(value);
    }

    function onDeliver(callbackId, event, payloadJson) {
        var entry = callbacks.get(callbackId);
        if (!entry) {
            return;
        }
        var info = handlerInfo.get(callbackId) || { event: event, eventId: 0 };
        entry.fn({
            event: info.event || event,
            id: info.eventId,
            payload: parseJson(payloadJson)
        });
        if (entry.once) {
            callbacks.delete(callbackId);
            handlerInfo.delete(callbackId);
        }
    }

    function sendInvoke(command, argsJson, requestId) {
        if (bridge) {
            bridge.invoke(command, argsJson, requestId);
            return;
        }
        pending.push([command, argsJson, requestId]);
    }

    function flushPending() {
        while (pending.length > 0) {
            var item = pending.shift();
            bridge.invoke(item[0], item[1], item[2]);
        }
    }

    window.__TAURI_INTERNALS__ = {
        metadata: { currentWindow: { label: windowLabel } },

        transformCallback: function (fn, once) {
            var id = nextCallbackId++;
            callbacks.set(id, { fn: fn, once: !!once });
            return id;
        },

        invoke: function (command, args, options) {
            return new Promise(function (resolve, reject) {
                var requestId = nextRequestId++;
                var safeArgs = args === undefined || args === null ? {} : args;
                var argsJson = "{}";
                try {
                    argsJson = JSON.stringify(safeArgs);
                } catch (e) {
                    argsJson = "{}";
                }
                requests.set(requestId, { resolve: resolve, reject: reject, command: command, args: safeArgs });
                sendInvoke(command, argsJson, requestId);
            });
        }
    };

    window.__TAURI_EVENT_PLUGIN_INTERNALS__ = {
        unregisterListener: function (event, eventId) {
            var entry = listeners.get(eventId);
            if (entry) {
                handlerInfo.delete(entry.handler);
                listeners.delete(eventId);
            }
        }
    };

    function setupChannel() {
        if (bridge) {
            return;
        }
        if (window.qt && window.qt.webChannelTransport && window.QWebChannel) {
            try {
                new window.QWebChannel(window.qt.webChannelTransport, function (channel) {
                    bridge = channel.objects.clackBridge;
                    bridge.reply.connect(onReply);
                    bridge.deliver.connect(onDeliver);
                    flushPending();
                    window.__clackShimReady = true;
                });
                return;
            } catch (e) {
                // 落到下面的重试
            }
        }
        window.setTimeout(setupChannel, 20);
    }

    setupChannel();

    // 验收用：把视口与舞台尺寸打到控制台，便于核对 reset_window_bounds 的换算。
    window.addEventListener("load", function () {
        var app = document.querySelector("#app");
        var stage = app ? window.getComputedStyle(app).getPropertyValue("--stage-width") : "";
        window.console.log("[shim] viewport " + window.innerWidth + "x" + window.innerHeight
            + " dpr " + window.devicePixelRatio + " stage " + stage
            + " preview " + document.body.classList.contains("preview"));
    });
})();
