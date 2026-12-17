#ifndef _DRAGON_WEB_H_
#define _DRAGON_WEB_H_

#include <esp_http_server.h>
#include <esp_netif.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <cstdlib>
#include <cstring>
#include <string>
#include <algorithm>

#include "config.h"
#include "dragon_leds.h"

// 手機控制網頁：連上 Wi-Fi 後自動啟動，手機打開 http://裝置IP/?k=密碼
class DragonWeb {
public:
    explicit DragonWeb(DragonLeds* leds) : leds_(leds) {
        xTaskCreate(&DragonWeb::TaskEntry, "dragon_web", 4096, this, 2, nullptr);
    }

    std::string GetIp() const { return ip_; }

private:
    DragonLeds* leds_;
    httpd_handle_t server_ = nullptr;
    std::string ip_;

    static void TaskEntry(void* arg) {
        static_cast<DragonWeb*>(arg)->Run();
        vTaskDelete(nullptr);
    }

    // 等到 Wi-Fi 拿到 IP 才啟動伺服器
    void Run() {
        while (true) {
            esp_netif_t* sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
            esp_netif_ip_info_t info;
            if (sta && esp_netif_get_ip_info(sta, &info) == ESP_OK && info.ip.addr != 0) {
                char buf[16];
                snprintf(buf, sizeof(buf), IPSTR, IP2STR(&info.ip));
                ip_ = buf;
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(2000));
        }

        httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
        cfg.max_uri_handlers = 8;
        if (httpd_start(&server_, &cfg) != ESP_OK) {
            ESP_LOGE("DragonWeb", "web server start failed");
            return;
        }
        Register("/", &DragonWeb::HandleRoot);
        Register("/api/color", &DragonWeb::HandleColor);
        Register("/api/flame", &DragonWeb::HandleFlame);
        Register("/api/off", &DragonWeb::HandleOff);
        Register("/api/bright", &DragonWeb::HandleBright);
        Register("/api/state", &DragonWeb::HandleState);
        ESP_LOGI("DragonWeb", "http://%s/?k=...", ip_.c_str());
    }

    void Register(const char* uri, esp_err_t (*handler)(httpd_req_t*)) {
        httpd_uri_t u = {};
        u.uri = uri;
        u.method = HTTP_GET;
        u.handler = handler;
        u.user_ctx = this;
        httpd_register_uri_handler(server_, &u);
    }

    static bool Query(httpd_req_t* req, const char* key, char* out, size_t n) {
        char q[200];
        if (httpd_req_get_url_query_str(req, q, sizeof(q)) != ESP_OK) return false;
        return httpd_query_key_value(q, key, out, n) == ESP_OK;
    }

    static bool Auth(httpd_req_t* req) {
        char k[48];
        if (!Query(req, "k", k, sizeof(k))) return false;
        return strcmp(k, DRAGON_WEB_KEY) == 0;
    }

    static esp_err_t Deny(httpd_req_t* req) {
        httpd_resp_set_status(req, "403 Forbidden");
        return httpd_resp_send(req, "forbidden", HTTPD_RESP_USE_STRLEN);
    }

    static bool ParseTarget(httpd_req_t* req, int& target) {
        char t[12];
        if (!Query(req, "t", t, sizeof(t))) return false;
        if (!strcmp(t, "eyes")) target = DragonLeds::kEyes;
        else if (!strcmp(t, "tail")) target = DragonLeds::kTail;
        else if (!strcmp(t, "mouth")) target = DragonLeds::kMouth;
        else if (!strcmp(t, "ring")) target = DragonLeds::kRing;
        else if (!strcmp(t, "all")) target = DragonLeds::kAll;
        else return false;
        return true;
    }

    static int Num(httpd_req_t* req, const char* key, int lo, int hi, int def) {
        char v[12];
        if (!Query(req, key, v, sizeof(v))) return def;
        return std::max(lo, std::min(hi, atoi(v)));
    }

    static DragonWeb* Self(httpd_req_t* req) { return static_cast<DragonWeb*>(req->user_ctx); }

    static esp_err_t Ok(httpd_req_t* req) { return httpd_resp_send(req, "ok", HTTPD_RESP_USE_STRLEN); }

    static esp_err_t HandleColor(httpd_req_t* req) {
        if (!Auth(req)) return Deny(req);
        int target;
        if (!ParseTarget(req, target)) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad target");
        Self(req)->leds_->SetZone(target, DragonLeds::Mode::kSolid,
                                  Num(req, "r", 0, 255, 0), Num(req, "g", 0, 255, 0), Num(req, "b", 0, 255, 0));
        return Ok(req);
    }

    static esp_err_t HandleFlame(httpd_req_t* req) {
        if (!Auth(req)) return Deny(req);
        int target;
        if (!ParseTarget(req, target)) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad target");
        Self(req)->leds_->SetZone(target, DragonLeds::Mode::kFlame, 255, 70, 0);
        return Ok(req);
    }

    static esp_err_t HandleOff(httpd_req_t* req) {
        if (!Auth(req)) return Deny(req);
        int target;
        if (!ParseTarget(req, target)) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad target");
        Self(req)->leds_->SetOff(target);
        return Ok(req);
    }

    static esp_err_t HandleBright(httpd_req_t* req) {
        if (!Auth(req)) return Deny(req);
        Self(req)->leds_->SetBrightness(Num(req, "v", 0, 100, 60));
        return Ok(req);
    }

    static esp_err_t HandleState(httpd_req_t* req) {
        if (!Auth(req)) return Deny(req);
        std::string s = Self(req)->leds_->StateJson();
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_send(req, s.c_str(), HTTPD_RESP_USE_STRLEN);
    }

    static esp_err_t HandleRoot(httpd_req_t* req) {
        if (!Auth(req)) return Deny(req);
        static const char kPage[] = R"HTML(<!doctype html><html lang="zh-Hant"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>小火 燈光控制</title>
<style>
body{font-family:sans-serif;max-width:420px;margin:auto;padding:16px;background:#111;color:#eee}
h2{margin:0 0 12px}
button{padding:12px 14px;margin:4px 4px 4px 0;font-size:16px;border:0;border-radius:8px;background:#333;color:#eee}
button.on{background:#e8590c;color:#fff}
input[type=color]{width:100%;height:64px;border:0;background:none}
input[type=range]{width:100%}
.sw{display:flex;flex-wrap:wrap}
.sw button{width:52px;height:52px;padding:0;border-radius:50%}
p{margin:14px 0 6px;color:#aaa}
</style></head><body>
<h2>小火 燈光控制</h2>
<p>要改哪裡</p>
<div id="tg"><button data-t="eyes">眼睛</button><button data-t="mouth">嘴巴</button><button data-t="tail">尾巴</button><button data-t="ring">光環</button><button data-t="all" class="on">全部</button></div>
<p>快速選色</p>
<div class="sw" id="sw"></div>
<p>自選顏色</p>
<input type="color" id="c" value="#ff6600">
<button id="apply">套用顏色</button>
<p>效果</p>
<button id="flame">火焰</button><button id="off">關燈</button>
<p>亮度 <span id="bv">60</span>%</p>
<input type="range" id="b" min="0" max="100" value="60">
<script>
var k=new URLSearchParams(location.search).get('k')||'',t='all';
var cols=['#ff0000','#ff6e00','#ffdc00','#00ff3c','#00dcff','#0050ff','#a000ff','#ffffff'];
function api(p){return fetch('/api/'+p+(p.indexOf('?')<0?'?':'&')+'k='+encodeURIComponent(k))}
function rgb(h){return [parseInt(h.substr(1,2),16),parseInt(h.substr(3,2),16),parseInt(h.substr(5,2),16)]}
function setColor(h){var v=rgb(h);api('color?t='+t+'&r='+v[0]+'&g='+v[1]+'&b='+v[2])}
var sw=document.getElementById('sw');
cols.forEach(function(h){var b=document.createElement('button');b.style.background=h;b.onclick=function(){setColor(h)};sw.appendChild(b)});
document.querySelectorAll('#tg button').forEach(function(b){b.onclick=function(){
 t=b.dataset.t;document.querySelectorAll('#tg button').forEach(function(x){x.className=''});b.className='on'}});
document.getElementById('apply').onclick=function(){setColor(document.getElementById('c').value)};
document.getElementById('flame').onclick=function(){api('flame?t='+t)};
document.getElementById('off').onclick=function(){api('off?t='+t)};
var br=document.getElementById('b');
br.oninput=function(){document.getElementById('bv').textContent=br.value};
br.onchange=function(){api('bright?v='+br.value)};
</script></body></html>)HTML";
        httpd_resp_set_type(req, "text/html");
        return httpd_resp_send(req, kPage, HTTPD_RESP_USE_STRLEN);
    }
};

#endif // _DRAGON_WEB_H_
