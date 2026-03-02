#include "esp_http_server.h"
#include "esp_timer.h"
#include "esp_camera.h"
#include "img_converters.h"
#include "camera_index.h"
#include "Arduino.h"
#include <WiFi.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

// Face detection headers removed as they are incompatible with modern ESP32 core v3.x

typedef struct {
    httpd_req_t *req;
    size_t len;
} jpg_chunking_t;

#define PART_BOUNDARY "123456789000000000000987654321"
static const char* _STREAM_CONTENT_TYPE = "multipart/x-mixed-replace;boundary=" PART_BOUNDARY;
static const char* _STREAM_BOUNDARY = "\r\n--" PART_BOUNDARY "\r\n";
static const char* _STREAM_PART = "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n";
#define STREAM_TIMEOUT_MS 5000  // 5 second timeout between frames

httpd_handle_t stream_httpd = NULL;
httpd_handle_t camera_httpd = NULL;
static SemaphoreHandle_t xCameraMutex = NULL;
static TaskHandle_t xWiFiTaskHandle = NULL;

static size_t jpg_encode_stream(void * arg, size_t index, const void* data, size_t len){
    jpg_chunking_t *j = (jpg_chunking_t *)arg;
    if(!index){ j->len = 0; }
    if(httpd_resp_send_chunk(j->req, (const char *)data, len) != ESP_OK){ return 0; }
    j->len += len;
    return len;
}

static esp_err_t capture_handler(httpd_req_t *req){
    camera_fb_t * fb = esp_camera_fb_get();
    if (!fb) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "image/jpeg");
    httpd_resp_set_hdr(req, "Content-Disposition", "inline; filename=capture.jpg");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

    esp_err_t res = httpd_resp_send(req, (const char *)fb->buf, fb->len);
    esp_camera_fb_return(fb);
    return res;
}

// A simple HTML page that embeds the stream
static esp_err_t index_handler(httpd_req_t *req){
    httpd_resp_set_type(req, "text/html");
    const char* html = 
    "<html><head><title>ESP32-CAM</title>"
        "<style>"
        "  body { background: #1a1a1a; color: white; text-align: center; margin: 0; }"
        "  img { width: 100%; max-width: 800px; height: auto; border: 3px solid #333; }" // Scales it up!
        "  .container { padding: 20px; }"
        "</style></head>"
        "<body>"
        "  <div class='container'>"
        "    <h1>Live Feed</h1>"
        "    <img src='/stream' />" 
        "  </div>"
        "</body></html>";
    return httpd_resp_send(req, html, strlen(html));
}

static esp_err_t stream_handler(httpd_req_t *req){
    camera_fb_t * fb = NULL;
    esp_err_t res = ESP_OK;
    char part_buf[64];  // FIX #6: Changed from char * part_buf[64] to reduce stack usage
    uint32_t frame_count = 0;
    uint32_t timeout_frames = 0;
    const uint32_t max_timeout_frames = 100;  // ~10 seconds at 10fps

    res = httpd_resp_set_type(req, _STREAM_CONTENT_TYPE);
    if(res != ESP_OK) return res;

    while(true){
        // FIX #1: Add frame timeout - prevent infinite loop blocking threads
        fb = esp_camera_fb_get();
        if (!fb) {
            timeout_frames++;
            if(timeout_frames > max_timeout_frames) {
                // Timeout: camera not responding
                res = ESP_FAIL;
                break;
            }
            vTaskDelay(100 / portTICK_PERIOD_MS);
            continue;
        }
        
        timeout_frames = 0;  // Reset timeout counter on successful frame
        frame_count++;

        if(fb->format != PIXFORMAT_JPEG){
            // For non-JPEG formats, we must convert
            uint8_t * _jpg_buf = NULL;
            size_t _jpg_buf_len = 0;
            if(frame2jpg(fb, 80, &_jpg_buf, &_jpg_buf_len)){
                size_t hlen = snprintf(part_buf, 64, _STREAM_PART, _jpg_buf_len);
                httpd_resp_send_chunk(req, _STREAM_BOUNDARY, strlen(_STREAM_BOUNDARY));
                httpd_resp_send_chunk(req, (const char *)part_buf, hlen);
                res = httpd_resp_send_chunk(req, (const char *)_jpg_buf, _jpg_buf_len);
                free(_jpg_buf);
            } else {
                // FIX #2: Ensure frame return even if conversion fails
                res = ESP_FAIL;
            }
        } else {
            size_t hlen = snprintf(part_buf, 64, _STREAM_PART, fb->len);
            httpd_resp_send_chunk(req, _STREAM_BOUNDARY, strlen(_STREAM_BOUNDARY));
            httpd_resp_send_chunk(req, (const char *)part_buf, hlen);
            res = httpd_resp_send_chunk(req, (const char *)fb->buf, fb->len);
        }
        
        // FIX #2: Always return frame buffer in all paths
        esp_camera_fb_return(fb);
        
        if(res != ESP_OK) break;
    }
    
    return res;
}

static esp_err_t cmd_handler(httpd_req_t *req){
    char variable[32] = {0,};
    char value[32] = {0,};
    char query[64];

    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK) {
        if (httpd_query_key_value(query, "var", variable, sizeof(variable)) == ESP_OK &&
            httpd_query_key_value(query, "val", value, sizeof(value)) == ESP_OK) {
            
            int val = atoi(value);
            
            // FIX #4: Protect sensor access with mutex
            if(xCameraMutex && xSemaphoreTake(xCameraMutex, portMAX_DELAY) == pdTRUE) {
                sensor_t * s = esp_camera_sensor_get();
                if(s) {
                    if(!strcmp(variable, "framesize")) s->set_framesize(s, (framesize_t)val);
                    else if(!strcmp(variable, "quality")) s->set_quality(s, val);
                    else if(!strcmp(variable, "vflip")) s->set_vflip(s, val);
                    else if(!strcmp(variable, "hmirror")) s->set_hmirror(s, val);
                }
                xSemaphoreGive(xCameraMutex);
            }
        }
    }
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_send(req, NULL, 0);
}

void startCameraServer() {
    // FIX #4: Create mutex for thread-safe camera access
    if(!xCameraMutex) {
        xCameraMutex = xSemaphoreCreateMutex();
        if(!xCameraMutex) {
            Serial.println("Failed to create camera mutex!");
            return;
        }
    }
    
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = 80;
    config.stack_size = 4096;
    // IMPROVEMENT #2: Allow multiple concurrent client connections
    config.max_open_sockets = 8;  // Allow up to 8 concurrent clients (default is 4)
    config.lru_purge_enable = true;  // Purge least recently used socket on resource exhaustion
    config.recv_wait_timeout = 30;   // 30 second timeout on receive
    config.send_wait_timeout = 30;   // 30 second timeout on send

    // Use the index_handler we just created
    httpd_uri_t index_uri = { .uri = "/", .method = HTTP_GET, .handler = index_handler };
    httpd_uri_t cmd_uri = { .uri = "/control", .method = HTTP_GET, .handler = cmd_handler };
    httpd_uri_t stream_uri = { .uri = "/stream", .method = HTTP_GET, .handler = stream_handler };
    httpd_uri_t capture_uri = { .uri = "/capture", .method = HTTP_GET, .handler = capture_handler };

    Serial.printf("Starting web server on port: '%d'\n", config.server_port);
    if (httpd_start(&camera_httpd, &config) == ESP_OK) {
        httpd_register_uri_handler(camera_httpd, &index_uri);
        httpd_register_uri_handler(camera_httpd, &cmd_uri);
        httpd_register_uri_handler(camera_httpd, &stream_uri);
        httpd_register_uri_handler(camera_httpd, &capture_uri);
        Serial.printf("HTTP server configured for %d concurrent connections\n", config.max_open_sockets);
    }
}
// IMPROVEMENT #1: Dedicated WiFi monitoring task (non-blocking)
void wifiMonitorTask(void *pvParameters) {
    const TickType_t xDelay = pdMS_TO_TICKS(30000);  // Check every 30 seconds
    
    while(true) {
        vTaskDelay(xDelay);  // Sleep instead of blocking
        
        if(WiFi.status() != WL_CONNECTED) {
            Serial.println("[WiFi Task] WiFi disconnected! Attempting to reconnect...");
            WiFi.reconnect();
        }
    }
}

// Initialize WiFi monitoring task
void initWiFiMonitor() {
    if(!xWiFiTaskHandle) {
        BaseType_t xReturned = xTaskCreatePinnedToCore(
            wifiMonitorTask,           // Task function
            "WiFiMonitor",             // Task name
            2048,                      // Stack size (reduced, only WiFi checks)
            NULL,                      // Parameter
            1,                         // Priority (low priority)
            &xWiFiTaskHandle,          // Task handle
            0                          // Core 0 (let core 1 handle HTTP)
        );
        
        if(xReturned == pdPASS) {
            Serial.println("WiFi monitor task created successfully");
        } else {
            Serial.println("Failed to create WiFi monitor task");
        }
    }
}
