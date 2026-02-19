#include "lvgl.h"      /* https://github.com/lvgl/lvgl.git */
#include "AXS15231B.h"
#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#include "time.h"

static lv_color_t *buf;
static lv_color_t *buf1;

uint8_t ALS_ADDRESS = 0x3B;
#define TOUCH_IICSCL 10
#define TOUCH_IICSDA 15
#define TOUCH_INT 11
#define TOUCH_RES 16

#define AXS_TOUCH_ONE_POINT_LEN             6
#define AXS_TOUCH_BUF_HEAD_LEN              2

#define AXS_TOUCH_GESTURE_POS               0
#define AXS_TOUCH_POINT_NUM                 1
#define AXS_TOUCH_EVENT_POS                 2
#define AXS_TOUCH_X_H_POS                   2
#define AXS_TOUCH_X_L_POS                   3
#define AXS_TOUCH_ID_POS                    4
#define AXS_TOUCH_Y_H_POS                   4
#define AXS_TOUCH_Y_L_POS                   5
#define AXS_TOUCH_WEIGHT_POS                6
#define AXS_TOUCH_AREA_POS                  7

#define AXS_GET_POINT_NUM(buf) buf[AXS_TOUCH_POINT_NUM]
#define AXS_GET_GESTURE_TYPE(buf)  buf[AXS_TOUCH_GESTURE_POS]
#define AXS_GET_POINT_X(buf,point_index) (((uint16_t)(buf[AXS_TOUCH_ONE_POINT_LEN*point_index+AXS_TOUCH_X_H_POS] & 0x0F) <<8) + (uint16_t)buf[AXS_TOUCH_ONE_POINT_LEN*point_index+AXS_TOUCH_X_L_POS])
#define AXS_GET_POINT_Y(buf,point_index) (((uint16_t)(buf[AXS_TOUCH_ONE_POINT_LEN*point_index+AXS_TOUCH_Y_H_POS] & 0x0F) <<8) + (uint16_t)buf[AXS_TOUCH_ONE_POINT_LEN*point_index+AXS_TOUCH_Y_L_POS])
#define AXS_GET_POINT_EVENT(buf,point_index) (buf[AXS_TOUCH_ONE_POINT_LEN*point_index+AXS_TOUCH_EVENT_POS] >> 6)

// lv_obj_t *ui_cartext = NULL;

// void my_disp_flush(lv_disp_drv_t *disp, const lv_area_t *area,
//                    lv_color_t *color_p) {
//     uint32_t w = (area->x2 - area->x1 + 1);
//     uint32_t h = (area->y2 - area->y1 + 1);

//     #ifdef LCD_SPI_DMA
//         char i = 0;
// 		while (get_lcd_spi_dma_write())
// 		{
// 			i = i >> 1;
// 			lcd_PushColors(0, 0, 0, 0, NULL);
// 		}
//     #endif
//       lcd_PushColors(area->x1, area->y1, w, h, (uint16_t *)&color_p->full);

//     #ifdef LCD_SPI_DMA

//     #else
//         lv_disp_flush_ready(disp);
//     #endif
// }

void my_disp_flush(lv_display_t *disp, const lv_area_t *area, uint8_t* px_map) {
    /*Copy `px map` to the `area`*/
    Serial.println("Start data flush");
    uint32_t w = (area->x2 - area->x1 + 1);
    uint32_t h = (area->y2 - area->y1 + 1);
    lv_draw_sw_rgb565_swap(px_map, w * h);
    lcd_PushColors_rotated_90(area->x1, area->y1, w, h, (uint16_t*)px_map);
    Serial.println("Data flushed");

    lv_disp_flush_ready(disp);
}

static uint32_t my_tick(void) {
    return millis();
}

// uint8_t read_touchpad_cmd[11] = {0xb5, 0xab, 0xa5, 0x5a, 0x0, 0x0, 0x0, 0x8};
// void my_touchpad_read(lv_indev_drv_t *indev_driver, lv_indev_data_t *data) {
//     uint8_t buff[20] = {0};

//     Wire.beginTransmission(0x3B);
//     Wire.write(read_touchpad_cmd, 8);
//     Wire.endTransmission();
//     Wire.requestFrom(0x3B, 8);
//     while (!Wire.available());
//     Wire.readBytes(buff, 8);

//     uint16_t pointX;
//     uint16_t pointY;
//     uint16_t type = 0;

//     type = AXS_GET_GESTURE_TYPE(buff);
//     pointX = AXS_GET_POINT_X(buff,0);
//     pointY = AXS_GET_POINT_Y(buff,0);

//     if (!type && (pointX || pointY)) {
//         if(pointX > 640) pointX = 640;
//         if(pointY > 180) pointY = 180;
//         data->state = LV_INDEV_STATE_PR;
//         data->point.x = pointY;
//         data->point.y = pointX;

//         char buf[20] = {0};
//         sprintf(buf, "(%d, %d)", data->point.x, data->point.y);
//         if(ui_cartext != NULL)
//         lv_label_set_text(ui_cartext, buf);
//     }
//     else {
//         data->state = LV_INDEV_STATE_REL;
//     }
// }

lv_style_t font_style;
struct board_row {
    lv_obj_t* bus_number;
    lv_obj_t* destination;
    lv_obj_t* delay;
    lv_obj_t* minutes;
    lv_obj_t* minute_mark;
};
struct board_row board_rows[4];

void wifi_connect() {
    if (WiFi.status() != WL_CONNECTED) {
        WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
        Serial.println("Connecting");
        while(WiFi.status() != WL_CONNECTED) {
            delay(500);
            Serial.print(".");
        }
        Serial.println("");
        Serial.print("Connected to WiFi network with IP Address: ");
        Serial.println(WiFi.localIP());
    }
}

void update_data(lv_timer_t* timer) {
    // TODO: Adjust timer period if time drifts
    // Ensure we have connection
    wifi_connect();

    HTTPClient http;
    // 8591277 == Militar Langstrasse
    Serial.println("Initiating query");
    http.begin("https://search.ch/timetable/api/stationboard.json?stop=8591277&limit=4&show_delays=1");

    int httpResponseCode = http.GET();
    
    JsonDocument doc;
    if (httpResponseCode>0) {
        Serial.print("HTTP Response code: ");
        Serial.println(httpResponseCode);
        String payload = http.getString();
        deserializeJson(doc, payload);
        Serial.println(payload);
    }
    else {
        Serial.print("Error code: ");
        Serial.println(httpResponseCode);
        return;
    }
    // Free resources
    http.end();

    struct tm now_tm;
    if(!getLocalTime(&now_tm)){
        Serial.println("Failed to obtain time");
        return;
    }
    
    for (int i = 0; i < 4; i++) {
        JsonDocument row = doc["connections"][i];
        const char* bus_number = row["line"];
        const char* bus_dest = (const char*)(row["terminal"]["name"]) + 8; //+8 to remove "Zurich, "
        int bus_delay = 0;
        bool cancelled = false;
        if (row["arr_delay"].is<JsonString>()) {
            if (strcmp(row["arr_delay"], "X") == 0) {
                cancelled = true;
            } else {
                bus_delay = row["arr_delay"].as<int>();
            }
        }
        if (row["dep_delay"].is<JsonString>()) {
            if (strcmp(row["dep_delay"], "X") == 0) {
                cancelled = true;
            } else {
                bus_delay = max(bus_delay, row["dep_delay"].as<int>());
            }
        }
        struct tm bus_tm;
        strptime(row["time"], "%Y-%m-%d %H:%M:%S", &bus_tm);

        time_t now = mktime(&now_tm);
        time_t bus = mktime(&bus_tm);

        int diff_min = 0;
        if (!cancelled) {
            diff_min = ((int)(difftime(bus, now)) / 60) + bus_delay;
        }

        Serial.printf("Updating bus number to %s\n", bus_number);
        lv_label_set_text(board_rows[i].bus_number, bus_number);
        
        Serial.printf("Updating bus destination to %s\n", bus_dest);
        lv_label_set_text(board_rows[i].destination, bus_dest);
        
        Serial.printf("Updating bus delay to %d\n", bus_delay);
        if (diff_min >= 60) {
            diff_min = 60;
            lv_label_set_text(board_rows[i].delay, ">");
        } else {
            lv_label_set_text(board_rows[i].delay, "");
        }
        Serial.printf("Updating minutes to come to %d\n", diff_min);
        if (diff_min <= 0) {
            lv_label_set_text(board_rows[i].minutes, cancelled ? "X" : "ý"); // symbol for the bus
            lv_label_set_text(board_rows[i].minute_mark, "");
        } else {
            lv_label_set_text_fmt(board_rows[i].minutes, "%d", diff_min);
            lv_label_set_text(board_rows[i].minute_mark, "'");
        }
    }

    Serial.println("Finished Updating");
}

lv_obj_t* create_label_on_grid(lv_obj_t* parent, lv_grid_align_t align, int x, int y) {
    lv_obj_t* obj = lv_label_create(parent);
    lv_obj_set_grid_cell(obj, align, x, 1, LV_GRID_ALIGN_END, y, 1);
    lv_obj_add_style(obj, &font_style, 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(0xFEF800), 0);
    lv_label_set_long_mode(obj, LV_LABEL_LONG_SCROLL);
    lv_obj_set_style_pad_row(obj, 0, 0);
    lv_obj_set_style_pad_column(obj, 0, 0);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_outline_width(obj, 0, 0);
    return obj;
}

bool result = false;
void setup() {
    Serial.begin(115200);

    wifi_connect();
    configTime(3600, 0, NTP_SERVER1, NTP_SERVER2);

    if (!LittleFS.begin(true)) {
        Serial.println("LittleFS Mount Failed");
        return;
    }

    // pinMode(TOUCH_RES, OUTPUT);
    // digitalWrite(TOUCH_RES, HIGH);delay(2);
    // digitalWrite(TOUCH_RES, LOW);delay(10);
    // digitalWrite(TOUCH_RES, HIGH);delay(2);

    // Wire.begin(TOUCH_IICSDA, TOUCH_IICSCL);

    pinMode(TFT_BL, OUTPUT);
    digitalWrite(TFT_BL, HIGH);

    axs15231_init();
    lv_init();
    lv_tick_set_cb(my_tick);
    
    size_t buffer_size = sizeof(lv_color_t) * TFT_WIDTH * TFT_HEIGHT;
    buf = (lv_color_t *)ps_malloc(buffer_size);
    if (buf == NULL) {
      while (1) {
        Serial.println("buf NULL");
        delay(500);
      }
    }

    buf1 = (lv_color_t *)ps_malloc(buffer_size);
    if (buf1 == NULL) {
      while (1) {
        Serial.println("buf NULL");
        delay(500);
      }
    }

    // Inittialize display
    lv_display_t* my_display = lv_display_create(TFT_HEIGHT, TFT_WIDTH);
    lv_display_set_flush_cb(my_display, my_disp_flush);
    lv_display_set_buffers(my_display, buf, buf1, buffer_size, LV_DISPLAY_RENDER_MODE_FULL);

    // Inittialize font
    lv_font_t* font = lv_tiny_ttf_create_file("A:/BOV.ttf", 36);
    lv_style_init(&font_style);
    lv_style_set_text_font(&font_style, font);
    // Touchpad stuff disable for now
    // static lv_indev_drv_t indev_drv;
    // lv_indev_drv_init(&indev_drv);
    // indev_drv.type = LV_INDEV_TYPE_POINTER;
    // indev_drv.read_cb = my_touchpad_read;
    // lv_indev_drv_register(&indev_drv);

    // Set background object and colour
    lv_obj_t* active = lv_screen_active();
    lv_obj_set_style_bg_color(active, lv_color_hex(0x1F1A17), LV_PART_MAIN);

    // Setup Stationboard grid, get official numbers and multiply by 3
    static lv_coord_t col_dsc[] = {15+63, 12, 429, 6, 15, 3, 39, 3, 6, LV_GRID_TEMPLATE_LAST};
    static lv_coord_t row_dsc[] = {8+42, 42, 42, 42, LV_GRID_TEMPLATE_LAST};
    
    lv_obj_set_layout(active, LV_LAYOUT_GRID);
    lv_obj_set_grid_dsc_array(active, col_dsc, row_dsc);
    lv_obj_set_style_pad_row(active, 0, 0);
    lv_obj_set_style_pad_column(active, 0, 0);

    for (int i = 0; i < 4; i++) {
        Serial.println("Setting bus number");
        board_rows[i].bus_number = create_label_on_grid(active, LV_GRID_ALIGN_END, 0, i);

        Serial.println("Setting destination number");
        board_rows[i].destination = create_label_on_grid(active, LV_GRID_ALIGN_START, 2, i);
        
        Serial.println("Setting delay");
        board_rows[i].delay = create_label_on_grid(active, LV_GRID_ALIGN_CENTER, 4, i);
        
        Serial.println("Setting minutes");
        board_rows[i].minutes = create_label_on_grid(active, LV_GRID_ALIGN_END, 6, i);

        Serial.println("Setting minute mark");
        board_rows[i].minute_mark = create_label_on_grid(active, LV_GRID_ALIGN_START, 8, i);
    }

    lv_timer_t * timer = lv_timer_create(update_data, 60 * 1000, nullptr);
    lv_timer_set_repeat_count(timer, -1);
    lv_timer_ready(timer);
}

extern uint32_t transfer_num;
extern size_t lcd_PushColors_len;
void loop() {
    delay(500);
    if (transfer_num <= 0 && lcd_PushColors_len <= 0) {
        lv_timer_handler();
    }

    if (transfer_num <= 1 && lcd_PushColors_len > 0) {
        lcd_PushColors(0, 0, 0, 0, NULL);
    }
}

