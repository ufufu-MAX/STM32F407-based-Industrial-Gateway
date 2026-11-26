#include "TFT.h"
#include "can_task.h"
#include "main.h"
#include "spi.h"
#include "task.h"
#include "lvgl.h"

#define TFT_WIDTH           240U
#define TFT_HEIGHT          240U
#define TFT_BUFFER_LINES    20U

#define TFT_CS_PORT         GPIOG
#define TFT_CS_PIN          GPIO_PIN_11
#define TFT_DC_PORT         GPIOG
#define TFT_DC_PIN          GPIO_PIN_12
#define TFT_RST_PORT        GPIOG
#define TFT_RST_PIN         GPIO_PIN_13
#define TFT_BL_PORT         GPIOG
#define TFT_BL_PIN          GPIO_PIN_14

#define TFT_COLOR_BG        0x101820U
#define TFT_COLOR_WHITE     0xF2F4F5U
#define TFT_COLOR_MUTED     0x9AA7B0U
#define TFT_COLOR_GREEN     0x44D17AU
#define TFT_COLOR_YELLOW    0xFFC857U
#define TFT_COLOR_RED       0xFF5C5CU

extern SPI_HandleTypeDef hspi3;

static lv_disp_drv_t TFT_DisplayDriver;
static lv_color_t TFT_DrawBuffer[TFT_WIDTH * TFT_BUFFER_LINES];

static void TFT_WriteCommand(uint8_t command, const uint8_t *data, uint16_t size)
{
    HAL_StatusTypeDef status;

    HAL_GPIO_WritePin(TFT_CS_PORT, TFT_CS_PIN, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(TFT_DC_PORT, TFT_DC_PIN, GPIO_PIN_RESET);
    status = HAL_SPI_Transmit(&hspi3, &command, 1U, 100U);
    if ((status == HAL_OK) && (size > 0U))
    {
        HAL_GPIO_WritePin(TFT_DC_PORT, TFT_DC_PIN, GPIO_PIN_SET);
        status = HAL_SPI_Transmit(&hspi3, (uint8_t *)data, size, 100U);
    }
    HAL_GPIO_WritePin(TFT_CS_PORT, TFT_CS_PIN, GPIO_PIN_SET);

    if (status != HAL_OK)
    {
        Error_Handler();
    }
}

static void TFT_Flush(lv_disp_drv_t *display, const lv_area_t *area, lv_color_t *color)
{
    uint8_t columns[4];
    uint8_t rows[4];
    uint32_t pixel_count;
    HAL_StatusTypeDef status;

    (void)display;

    columns[0] = (uint8_t)((uint16_t)area->x1 >> 8U);
    columns[1] = (uint8_t)area->x1;
    columns[2] = (uint8_t)((uint16_t)area->x2 >> 8U);
    columns[3] = (uint8_t)area->x2;
    rows[0] = (uint8_t)((uint16_t)area->y1 >> 8U);
    rows[1] = (uint8_t)area->y1;
    rows[2] = (uint8_t)((uint16_t)area->y2 >> 8U);
    rows[3] = (uint8_t)area->y2;

    TFT_WriteCommand(0x2AU, columns, sizeof(columns));
    TFT_WriteCommand(0x2BU, rows, sizeof(rows));
    TFT_WriteCommand(0x2CU, NULL, 0U);

    pixel_count = (uint32_t)(area->x2 - area->x1 + 1) *
                  (uint32_t)(area->y2 - area->y1 + 1);
    HAL_GPIO_WritePin(TFT_CS_PORT, TFT_CS_PIN, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(TFT_DC_PORT, TFT_DC_PIN, GPIO_PIN_SET);
    status = HAL_SPI_Transmit_DMA(&hspi3, (uint8_t *)color,
                                  (uint16_t)(pixel_count * sizeof(lv_color_t)));
    if (status != HAL_OK)
    {
        HAL_GPIO_WritePin(TFT_CS_PORT, TFT_CS_PIN, GPIO_PIN_SET);
        Error_Handler();
    }
}

static lv_obj_t *TFT_CreateLabel(lv_obj_t *parent, int16_t x, int16_t y,
                                 const lv_font_t *font, uint32_t color)
{
    lv_obj_t *label = lv_label_create(parent);

    lv_obj_set_pos(label, x, y);
    lv_obj_set_style_text_font(label, font, LV_PART_MAIN);
    lv_obj_set_style_text_color(label, lv_color_hex(color), LV_PART_MAIN);
    return label;
}

void TFT_Task(void *argument)
{
    static const uint8_t pixel_format = 0x55U;
    static const uint8_t memory_access = 0x00U;
    static const uint8_t porch[] = {0x0CU, 0x0CU, 0x00U, 0x33U, 0x33U};
    static const uint8_t gate_control = 0x35U;
    static const uint8_t vcom = 0x19U;
    static const uint8_t lcm_control = 0x2CU;
    static const uint8_t vdv_vrh_enable = 0x01U;
    static const uint8_t vrh = 0x12U;
    static const uint8_t vdv = 0x20U;
    static const uint8_t frame_rate = 0x0FU;
    static const uint8_t power_control[] = {0xA4U, 0xA1U};
    static const uint8_t gamma_positive[] = {
        0xD0U, 0x04U, 0x0DU, 0x11U, 0x13U, 0x2BU, 0x3FU,
        0x54U, 0x4CU, 0x18U, 0x0DU, 0x0BU, 0x1FU, 0x23U
    };
    static const uint8_t gamma_negative[] = {
        0xD0U, 0x04U, 0x0CU, 0x11U, 0x13U, 0x2CU, 0x3FU,
        0x44U, 0x51U, 0x2FU, 0x1FU, 0x1FU, 0x20U, 0x23U
    };
    lv_disp_draw_buf_t draw_buffer;
    lv_obj_t *screen;
    lv_obj_t *title;
    lv_obj_t *can_status;
    lv_obj_t *node1_status;
    lv_obj_t *temperature;
    lv_obj_t *node1_detail;
    lv_obj_t *node2_status;
    lv_obj_t *speed;
    lv_obj_t *node2_detail;
    lv_obj_t *alarm;
    lv_obj_t *line;
    TickType_t last_update;
    uint32_t last_lv_tick;
    uint32_t now;
    uint32_t humidity;
    uint32_t voltage;
    uint32_t current;

    (void)argument;

    HAL_GPIO_WritePin(TFT_BL_PORT, TFT_BL_PIN, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(TFT_CS_PORT, TFT_CS_PIN, GPIO_PIN_SET);
    HAL_GPIO_WritePin(TFT_DC_PORT, TFT_DC_PIN, GPIO_PIN_SET);
    HAL_GPIO_WritePin(TFT_RST_PORT, TFT_RST_PIN, GPIO_PIN_SET);
    HAL_GPIO_WritePin(TFT_RST_PORT, TFT_RST_PIN, GPIO_PIN_RESET);
    vTaskDelay(pdMS_TO_TICKS(20U));
    HAL_GPIO_WritePin(TFT_RST_PORT, TFT_RST_PIN, GPIO_PIN_SET);
    vTaskDelay(pdMS_TO_TICKS(120U));

    TFT_WriteCommand(0x11U, NULL, 0U);
    vTaskDelay(pdMS_TO_TICKS(120U));
    TFT_WriteCommand(0x3AU, &pixel_format, 1U);
    TFT_WriteCommand(0x36U, &memory_access, 1U);
    TFT_WriteCommand(0xB2U, porch, sizeof(porch));
    TFT_WriteCommand(0xB7U, &gate_control, 1U);
    TFT_WriteCommand(0xBBU, &vcom, 1U);
    TFT_WriteCommand(0xC0U, &lcm_control, 1U);
    TFT_WriteCommand(0xC2U, &vdv_vrh_enable, 1U);
    TFT_WriteCommand(0xC3U, &vrh, 1U);
    TFT_WriteCommand(0xC4U, &vdv, 1U);
    TFT_WriteCommand(0xC6U, &frame_rate, 1U);
    TFT_WriteCommand(0xD0U, power_control, sizeof(power_control));
    TFT_WriteCommand(0xE0U, gamma_positive, sizeof(gamma_positive));
    TFT_WriteCommand(0xE1U, gamma_negative, sizeof(gamma_negative));
    TFT_WriteCommand(0x21U, NULL, 0U);
    TFT_WriteCommand(0x29U, NULL, 0U);
    HAL_GPIO_WritePin(TFT_BL_PORT, TFT_BL_PIN, GPIO_PIN_SET);

    lv_init();
    lv_disp_draw_buf_init(&draw_buffer, TFT_DrawBuffer, NULL,
                          TFT_WIDTH * TFT_BUFFER_LINES);
    lv_disp_drv_init(&TFT_DisplayDriver);
    TFT_DisplayDriver.hor_res = TFT_WIDTH;
    TFT_DisplayDriver.ver_res = TFT_HEIGHT;
    TFT_DisplayDriver.draw_buf = &draw_buffer;
    TFT_DisplayDriver.flush_cb = TFT_Flush;
    lv_disp_drv_register(&TFT_DisplayDriver);

    screen = lv_scr_act();
    lv_obj_set_style_bg_color(screen, lv_color_hex(TFT_COLOR_BG), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, LV_PART_MAIN);

    title = TFT_CreateLabel(screen, 8, 4, &lv_font_montserrat_14, TFT_COLOR_WHITE);
    lv_label_set_text(title, "CAN MONITOR");
    can_status = TFT_CreateLabel(screen, 145, 4, &lv_font_montserrat_14, TFT_COLOR_GREEN);
    node1_status = TFT_CreateLabel(screen, 8, 32, &lv_font_montserrat_14, TFT_COLOR_MUTED);
    temperature = TFT_CreateLabel(screen, 8, 49, &lv_font_montserrat_22, TFT_COLOR_WHITE);
    node1_detail = TFT_CreateLabel(screen, 8, 81, &lv_font_montserrat_14, TFT_COLOR_MUTED);
    node2_status = TFT_CreateLabel(screen, 8, 117, &lv_font_montserrat_14, TFT_COLOR_MUTED);
    speed = TFT_CreateLabel(screen, 8, 134, &lv_font_montserrat_22, TFT_COLOR_WHITE);
    node2_detail = TFT_CreateLabel(screen, 8, 166, &lv_font_montserrat_14, TFT_COLOR_MUTED);
    alarm = TFT_CreateLabel(screen, 8, 207, &lv_font_montserrat_14, TFT_COLOR_GREEN);

    line = lv_obj_create(screen);
    lv_obj_set_size(line, 224, 1);
    lv_obj_set_pos(line, 8, 27);
    lv_obj_set_style_bg_color(line, lv_color_hex(0x35424CU), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(line, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(line, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(line, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(line, 0, LV_PART_MAIN);

    line = lv_obj_create(screen);
    lv_obj_set_size(line, 224, 1);
    lv_obj_set_pos(line, 8, 109);
    lv_obj_set_style_bg_color(line, lv_color_hex(0x35424CU), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(line, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(line, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(line, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(line, 0, LV_PART_MAIN);

    lv_label_set_text(node1_status, "NODE 1  WAIT");
    lv_label_set_text(temperature, "--.-- C");
    lv_label_set_text(node1_detail, "HUM --.--%   VOLT --.--V");
    lv_label_set_text(node2_status, "NODE 2  WAIT");
    lv_label_set_text(speed, "---- RPM");
    lv_label_set_text(node2_detail, "CUR --.--A   VIB -- mg");
    lv_label_set_text(alarm, "WAITING FOR DATA");

    last_update = xTaskGetTickCount();
    last_lv_tick = HAL_GetTick();

    for (;;)
    {
        now = HAL_GetTick();
        lv_tick_inc(now - last_lv_tick);
        last_lv_tick = now;

        if ((TickType_t)(xTaskGetTickCount() - last_update) >= pdMS_TO_TICKS(200U))
        {
            last_update = xTaskGetTickCount();

            if (Can_BusOff_Active != 0U)
            {
                lv_label_set_text(can_status, "BUS OFF");
                lv_obj_set_style_text_color(can_status, lv_color_hex(TFT_COLOR_RED), LV_PART_MAIN);
            }
            else
            {
                lv_label_set_text(can_status, "CAN READY");
                lv_obj_set_style_text_color(can_status, lv_color_hex(TFT_COLOR_GREEN), LV_PART_MAIN);
            }

            if (Can_Node1_Online == 0U)
            {
                lv_label_set_text(node1_status, "NODE 1  OFFLINE");
                lv_obj_set_style_text_color(node1_status, lv_color_hex(TFT_COLOR_MUTED), LV_PART_MAIN);
            }
            else if (Can_Node1_DataValid == 0U)
            {
                lv_label_set_text(node1_status, "NODE 1  STALE");
                lv_obj_set_style_text_color(node1_status, lv_color_hex(TFT_COLOR_YELLOW), LV_PART_MAIN);
            }
            else
            {
                lv_label_set_text(node1_status, "NODE 1  ONLINE");
                lv_obj_set_style_text_color(node1_status, lv_color_hex(TFT_COLOR_GREEN), LV_PART_MAIN);
            }

            if (Can_Node1_DataValid != 0U)
            {
                lv_label_set_text_fmt(temperature, "%u.%02u C",
                                      (unsigned int)((uint16_t)Can_Node1_Temperature / 100U),
                                      (unsigned int)((uint16_t)Can_Node1_Temperature % 100U));
                humidity = Can_Node1_Humidity_x100;
                voltage = Can_Node1_Voltage_mV;
                lv_label_set_text_fmt(node1_detail, "HUM %u.%02u%%   VOLT %u.%02uV",
                                      (unsigned int)(humidity / 100U),
                                      (unsigned int)(humidity % 100U),
                                      (unsigned int)(voltage / 1000U),
                                      (unsigned int)((voltage % 1000U) / 10U));
            }
            else
            {
                lv_label_set_text(temperature, "--.-- C");
                lv_label_set_text(node1_detail, "HUM --.--%   VOLT --.--V");
            }

            if (Can_Node2_Online == 0U)
            {
                lv_label_set_text(node2_status, "NODE 2  OFFLINE");
                lv_obj_set_style_text_color(node2_status, lv_color_hex(TFT_COLOR_MUTED), LV_PART_MAIN);
            }
            else if (Can_Node2_DataValid == 0U)
            {
                lv_label_set_text(node2_status, "NODE 2  STALE");
                lv_obj_set_style_text_color(node2_status, lv_color_hex(TFT_COLOR_YELLOW), LV_PART_MAIN);
            }
            else
            {
                lv_label_set_text(node2_status, "NODE 2  ONLINE");
                lv_obj_set_style_text_color(node2_status, lv_color_hex(TFT_COLOR_GREEN), LV_PART_MAIN);
            }

            if (Can_Node2_DataValid != 0U)
            {
                lv_label_set_text_fmt(speed, "%u RPM", (unsigned int)Can_Node2_Speed_rpm);
                current = Can_Node2_Current_mA;
                lv_label_set_text_fmt(node2_detail, "CUR %u.%02uA   VIB %u mg",
                                      (unsigned int)(current / 1000U),
                                      (unsigned int)((current % 1000U) / 10U),
                                      (unsigned int)Can_Node2_Vibration_mg);
            }
            else
            {
                lv_label_set_text(speed, "---- RPM");
                lv_label_set_text(node2_detail, "CUR --.--A   VIB -- mg");
            }

            if (Can_BusOff_Active != 0U)
            {
                lv_label_set_text(alarm, "CAN BUS OFF");
                lv_obj_set_style_text_color(alarm, lv_color_hex(TFT_COLOR_RED), LV_PART_MAIN);
            }
            else if ((Can_Node1_Range_Alarm != 0U) || (Can_Node2_Range_Alarm != 0U))
            {
                lv_label_set_text(alarm, "DATA RANGE ERROR");
                lv_obj_set_style_text_color(alarm, lv_color_hex(TFT_COLOR_RED), LV_PART_MAIN);
            }
            else
            {
                lv_label_set_text(alarm, "MONITORING");
                lv_obj_set_style_text_color(alarm, lv_color_hex(TFT_COLOR_GREEN), LV_PART_MAIN);
            }
        }

        lv_timer_handler();
        vTaskDelay(pdMS_TO_TICKS(5U));
    }
}

void TFT_SPI_TxCpltCallback(void)
{
    HAL_GPIO_WritePin(TFT_CS_PORT, TFT_CS_PIN, GPIO_PIN_SET);
    lv_disp_flush_ready(&TFT_DisplayDriver);
}

void TFT_SPI_ErrorCallback(void)
{
    HAL_GPIO_WritePin(TFT_CS_PORT, TFT_CS_PIN, GPIO_PIN_SET);
    Error_Handler();
}
