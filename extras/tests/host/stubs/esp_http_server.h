#pragma once
#include "esp_camera.h"
typedef void *httpd_handle_t;
typedef enum { HTTP_GET, HTTP_POST } httpd_method_t;
typedef struct httpd_req { void *user_ctx; size_t content_len; } httpd_req_t;
typedef struct { const char *uri; httpd_method_t method; esp_err_t (*handler)(httpd_req_t *r); void *user_ctx; } httpd_uri_t;
typedef int esp_err_t_dummy;
typedef esp_err_t (*httpd_open_func_t)(httpd_handle_t hd, int sockfd);
typedef struct { httpd_open_func_t open_fn; uint16_t server_port; uint16_t max_open_sockets; uint16_t max_uri_handlers; bool lru_purge_enable; uint16_t recv_wait_timeout; uint16_t send_wait_timeout; size_t stack_size; } httpd_config_t;
#define HTTPD_DEFAULT_CONFIG() {nullptr, 80, 7, 8, false, 5, 5, 4096}
#define HTTPD_RESP_USE_STRLEN -1
#define HTTPD_SOCK_ERR_TIMEOUT -3
typedef enum { HTTPD_400_BAD_REQUEST, HTTPD_500_INTERNAL_SERVER_ERROR } httpd_err_code_t;
esp_err_t httpd_start(httpd_handle_t *, const httpd_config_t *); esp_err_t httpd_register_uri_handler(httpd_handle_t, const httpd_uri_t *);
esp_err_t httpd_resp_set_type(httpd_req_t *, const char *); esp_err_t httpd_resp_set_hdr(httpd_req_t *, const char *, const char *);
esp_err_t httpd_resp_send(httpd_req_t *, const char *, ssize_t); esp_err_t httpd_resp_send_err(httpd_req_t *, httpd_err_code_t, const char *);
int httpd_req_recv(httpd_req_t *, char *, size_t);
esp_err_t httpd_resp_set_status(httpd_req_t *, const char *); esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *, const char *, char *, size_t);
esp_err_t httpd_req_get_url_query_str(httpd_req_t *, char *, size_t); esp_err_t httpd_query_key_value(const char *, const char *, char *, size_t);
