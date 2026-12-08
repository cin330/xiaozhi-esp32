#include "wifi_board.h"
#include "codecs/no_audio_codec.h"
#include "application.h"
#include "button.h"
#include "config.h"
#include "led/single_led.h"
#include "assets/lang_config.h"

#include "body_sense.h"
#include "eye_display.h"
#include "motion_engine.h"
#include "reflexes.h"
#include "robot_tools.h"
#include "servo_driver.h"
#include "spark_link.h"

#include <esp_log.h>
#include <esp_timer.h>
#include <driver/i2c_master.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_vendor.h>

#ifdef SH1106
#include <esp_lcd_panel_sh1106.h>
#endif

#define TAG "RobotDogBoard"

// 四足桌面机器狗：bread-compact-wifi 的音频、OLED、按键 + 4 路腿部舵机 + 头顶触摸 + 机身 IMU + 星火一号（MQTT）
class RobotDogBoard : public WifiBoard {
private:
    ServoDriver servos_;
    MotionEngine motion_{servos_};
    SparkLink spark_;
    BodySense body_{motion_};
    Reflexes reflexes_{motion_, body_};
    RobotContext robot_{motion_, servos_, spark_, body_, reflexes_};

    i2c_master_bus_handle_t display_i2c_bus_ = nullptr;
    esp_lcd_panel_io_handle_t panel_io_ = nullptr;
    esp_lcd_panel_handle_t panel_ = nullptr;
    Display* display_ = nullptr;
    EyeDisplay* eyes_ = nullptr;
    Button boot_button_;
    Button touch_button_;
    Button volume_up_button_;
    Button volume_down_button_;
    Button head_touch_;

    // ESP32 复位时屏幕和 IMU 不断电，复位正好落在传输中间的话，从设备会一直拉低 SDA，
    // I2C 驱动就会死等总线空闲直到看门狗报警。按 I2C 规范打最多 9 个 SCL 脉冲再发 STOP 把它放出来；
    // 放不出来说明线接错或模块坏了，返回 false 让调用方跳过屏幕和 IMU
    bool RecoverI2cBus() {
        gpio_config_t io = {};
        io.pin_bit_mask = (1ULL << DISPLAY_SDA_PIN) | (1ULL << DISPLAY_SCL_PIN);
        io.mode = GPIO_MODE_INPUT_OUTPUT_OD;
        io.pull_up_en = GPIO_PULLUP_ENABLE;
        gpio_set_level(DISPLAY_SDA_PIN, 1);
        gpio_set_level(DISPLAY_SCL_PIN, 1);
        gpio_config(&io);
        esp_rom_delay_us(10);

        for (int i = 0; i < 9 && gpio_get_level(DISPLAY_SDA_PIN) == 0; i++) {
            gpio_set_level(DISPLAY_SCL_PIN, 0);
            esp_rom_delay_us(5);
            gpio_set_level(DISPLAY_SCL_PIN, 1);
            esp_rom_delay_us(5);
        }
        // STOP：SCL 高电平时 SDA 由低变高
        gpio_set_level(DISPLAY_SCL_PIN, 0);
        esp_rom_delay_us(5);
        gpio_set_level(DISPLAY_SDA_PIN, 0);
        esp_rom_delay_us(5);
        gpio_set_level(DISPLAY_SCL_PIN, 1);
        esp_rom_delay_us(5);
        gpio_set_level(DISPLAY_SDA_PIN, 1);
        esp_rom_delay_us(10);

        int sda = gpio_get_level(DISPLAY_SDA_PIN);
        int scl = gpio_get_level(DISPLAY_SCL_PIN);
        gpio_reset_pin(DISPLAY_SDA_PIN);
        gpio_reset_pin(DISPLAY_SCL_PIN);
        if (sda == 0 || scl == 0) {
            ESP_LOGE(TAG, "I2C bus stuck (SDA=%d SCL=%d), skip OLED and IMU; check wiring on GPIO%d/%d",
                     sda, scl, DISPLAY_SDA_PIN, DISPLAY_SCL_PIN);
            return false;
        }
        return true;
    }

    void InitializeDisplayI2c() {
        i2c_master_bus_config_t bus_config = {
            .i2c_port = (i2c_port_t)0,
            .sda_io_num = DISPLAY_SDA_PIN,
            .scl_io_num = DISPLAY_SCL_PIN,
            .clk_source = I2C_CLK_SRC_DEFAULT,
            .glitch_ignore_cnt = 7,
            .intr_priority = 0,
            .trans_queue_depth = 0,
            .flags = {
                .enable_internal_pullup = 1,
            },
        };
        ESP_ERROR_CHECK(i2c_new_master_bus(&bus_config, &display_i2c_bus_));
    }

    void InitializeOledDisplay() {
        esp_lcd_panel_io_i2c_config_t io_config = {
            .dev_addr = 0x3C,
            // 杜邦线飞线时 400kHz 会时好时坏（扫描能找到 0x3C，初始化第一条命令却失败），100kHz 稳定
            .scl_speed_hz = 100 * 1000,
            .control_phase_bytes = 1,
            .dc_bit_offset = 6,
            .lcd_cmd_bits = 8,
            .lcd_param_bits = 8,
            .on_color_trans_done = nullptr,
            .user_ctx = nullptr,
            .flags = {
                .dc_low_on_data = 0,
                .disable_control_phase = 0,
            },
        };
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c(display_i2c_bus_, &io_config, &panel_io_));

        esp_lcd_panel_dev_config_t panel_config = {};
        panel_config.reset_gpio_num = GPIO_NUM_NC;
        panel_config.bits_per_pixel = 1;

        esp_lcd_panel_ssd1306_config_t ssd1306_config = {
            .height = static_cast<uint8_t>(DISPLAY_HEIGHT),
        };
        panel_config.vendor_config = &ssd1306_config;

#ifdef SH1106
        ESP_ERROR_CHECK(esp_lcd_new_panel_sh1106(panel_io_, &panel_config, &panel_));
#else
        ESP_ERROR_CHECK(esp_lcd_new_panel_ssd1306(panel_io_, &panel_config, &panel_));
#endif

        ESP_ERROR_CHECK(esp_lcd_panel_reset(panel_));
        if (esp_lcd_panel_init(panel_) != ESP_OK) {
            // 屏幕坏了或没接也不影响语音和动作
            ESP_LOGE(TAG, "Failed to initialize display");
            // 扫一遍总线，方便判断是没接上、SDA/SCL 接反还是地址不是 0x3C
            for (uint8_t addr = 0x08; addr < 0x78; addr++) {
                if (i2c_master_probe(display_i2c_bus_, addr, 20) == ESP_OK) {
                    ESP_LOGW(TAG, "I2C device found at 0x%02X", addr);
                }
            }
            display_ = new NoDisplay();
            return;
        }
        ESP_ERROR_CHECK(esp_lcd_panel_invert_color(panel_, false));
        ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel_, true));

        eyes_ = new EyeDisplay(panel_io_, panel_, DISPLAY_WIDTH, DISPLAY_HEIGHT, DISPLAY_MIRROR_X,
                               DISPLAY_MIRROR_Y);
        display_ = eyes_;
    }

    void InitializeButtons() {
        boot_button_.OnClick([this]() {
            auto& app = Application::GetInstance();
            if (app.GetDeviceState() == kDeviceStateStarting) {
                EnterWifiConfigMode();
                return;
            }
            app.ToggleChatState();
        });
        touch_button_.OnPressDown([this]() {
            Application::GetInstance().StartListening();
        });
        touch_button_.OnPressUp([this]() {
            Application::GetInstance().StopListening();
        });

        volume_up_button_.OnClick([this]() {
            auto codec = GetAudioCodec();
            auto volume = codec->output_volume() + 10;
            if (volume > 100) {
                volume = 100;
            }
            codec->SetOutputVolume(volume);
            GetDisplay()->ShowNotification(Lang::Strings::VOLUME + std::to_string(volume));
        });

        volume_up_button_.OnLongPress([this]() {
            GetAudioCodec()->SetOutputVolume(100);
            GetDisplay()->ShowNotification(Lang::Strings::MAX_VOLUME);
        });

        volume_down_button_.OnClick([this]() {
            auto codec = GetAudioCodec();
            auto volume = codec->output_volume() - 10;
            if (volume < 0) {
                volume = 0;
            }
            codec->SetOutputVolume(volume);
            GetDisplay()->ShowNotification(Lang::Strings::VOLUME + std::to_string(volume));
        });

        volume_down_button_.OnLongPress([this]() {
            GetAudioCodec()->SetOutputVolume(0);
            GetDisplay()->ShowNotification(Lang::Strings::MUTED);
        });

        // 头顶 TTP223：一按下眼睛就眯起来；短按算拍一下，按住或连着摸几下算摸头
        head_touch_.OnPressDown([this]() { reflexes_.OnHeadTouch(true); });
        head_touch_.OnPressUp([this]() { reflexes_.OnHeadTouch(false); });
        head_touch_.OnClick([this]() { reflexes_.Post(RobotEvent::kHeadTap); });
        head_touch_.OnDoubleClick([this]() { reflexes_.Post(RobotEvent::kHeadTap); });  // 连拍两下不会再报单击
        head_touch_.OnLongPress([this]() { reflexes_.Post(RobotEvent::kHeadPat); });
        head_touch_.OnMultipleClick([this]() { reflexes_.Post(RobotEvent::kHeadPat); }, 3);
    }

    void InitializeSpark() {
        spark_.OnEvent([this](const std::string& event, const std::string& ir_code) {
            if (event == SPARK_EVT_APPROACH) {
                reflexes_.Post(RobotEvent::kApproach);
            } else if (event == SPARK_EVT_IR_RECV) {
                ESP_LOGI(TAG, "IR received: %s", ir_code.c_str());
            }
        });
        spark_.Start();
    }

public:
    RobotDogBoard() :
        boot_button_(BOOT_BUTTON_GPIO),
        touch_button_(TOUCH_BUTTON_GPIO),
        volume_up_button_(VOLUME_UP_BUTTON_GPIO),
        volume_down_button_(VOLUME_DOWN_BUTTON_GPIO),
        head_touch_(HEAD_TOUCH_GPIO, true, HEAD_PAT_MS) {
        // 板型构造是不改小智核心就能做到的最早时机：先让舵机输出站立姿态（方案第四节“上电顺序”）
        servos_.Init();
        // 总线拉低可能只是开机瞬间的，隔一会儿再试几次（最多多等 1 秒）
        bool i2c_ok = RecoverI2cBus();
        for (int i = 0; i < 5 && !i2c_ok; i++) {
            vTaskDelay(pdMS_TO_TICKS(200));
            i2c_ok = RecoverI2cBus();
        }
        if (i2c_ok) {
            InitializeDisplayI2c();
            InitializeOledDisplay();
        } else {
            display_ = new NoDisplay();
        }
        InitializeButtons();
        motion_.Start();
        reflexes_.Start(eyes_);
        // IMU 和 OLED 共用 I2C 总线；没接 IMU 也照常运行，只是没有姿态事件
        body_.OnEvent([this](RobotEvent event) { reflexes_.Post(event); });
        if (display_i2c_bus_ != nullptr) {
            body_.Start(display_i2c_bus_);
        }
        InitializeSpark();
        RegisterRobotTools(robot_);
    }

    virtual Led* GetLed() override {
        static SingleLed led(BUILTIN_LED_GPIO);
        return &led;
    }

    virtual AudioCodec* GetAudioCodec() override {
        static NoAudioCodecSimplex audio_codec(AUDIO_INPUT_SAMPLE_RATE, AUDIO_OUTPUT_SAMPLE_RATE,
            AUDIO_I2S_SPK_GPIO_BCLK, AUDIO_I2S_SPK_GPIO_LRCK, AUDIO_I2S_SPK_GPIO_DOUT,
            AUDIO_I2S_MIC_GPIO_SCK, AUDIO_I2S_MIC_GPIO_WS, AUDIO_I2S_MIC_GPIO_DIN);
        return &audio_codec;
    }

    virtual Display* GetDisplay() override {
        return display_;
    }
};

DECLARE_BOARD(RobotDogBoard);
