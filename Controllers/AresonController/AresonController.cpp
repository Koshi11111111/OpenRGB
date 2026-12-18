/*---------------------------------------------------------*\
| AresonController.cpp                                      |
|                                                           |
|   Driver for Areson mice                                  |
|                                                           |
|   Morgan Guimard (morg)                       29 Jan 2022 |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include <string.h>
#include <chrono>
#include <thread>
#include "StringUtils.h"
#include "AresonController.h"

AresonController::AresonController(hid_device* dev_handle, const hid_device_info& info, std::string dev_name)
{
    dev                 = dev_handle;
    location            = info.path;
    name                = dev_name;

    last_mode_value       = 0xFF;
    last_brightness_value = 0xFF;
    last_color            = 0;
}

AresonController::~AresonController()
{
    hid_close(dev);
}

std::string AresonController::GetDeviceLocation()
{
    return("HID: " + location);
}

std::string AresonController::GetNameString()
{
    return(name);
}

std::string AresonController::GetSerialString()
{
    wchar_t serial_string[128];
    int ret = hid_get_serial_number_string(dev, serial_string, 128);

    if(ret != 0)
    {
        return("");
    }

    return(StringUtils::wstring_to_string(serial_string));
}

unsigned char AresonController::GetSpeedValue(unsigned char speed, unsigned char mode_value)
{
    unsigned char speed_values_lookup_high[ARESON_SPEED_MAX] =
    {
        0xFF,  0xE6, 0xD2, 0xBe, 0xAA, 0x96, 0x82, 0x6E, 0x46, 0x28
    };

        unsigned char speed_values_lookup_low[ARESON_SPEED_MAX] =
    {
        0x2D,  0x28, 0x23, 0x1E, 0x19, 0x13, 0x0F, 0x0A, 0x05, 0x03
    };

    switch (mode_value)
    {
        case BREATHING_MODE_VALUE:
        case SPECRTUM_CYCLE_MODE_VALUE:
        case SINGLE_COLOR_WAVE_MODE_VALUE:
        case BREATHING_COLORFUL_MODE_VALUE:
            return speed_values_lookup_high[speed -1];

        case RAINBOW_WAVE_MODE_VALUE:
            return speed_values_lookup_low[speed -1];

        default:
            return 0;
    }
}

void AresonController::SetMode(RGBColor color, unsigned char brightness, unsigned char speed, unsigned char mode_value)
{
    /*---------------------------------------------------------*\
    | Init the packet buffer                                    |
    \*---------------------------------------------------------*/
    unsigned char usb_buf[ARESON_PACKET_SIZE];

    memset(usb_buf, 0x00, sizeof(usb_buf));

    /*---------------------------------------------------------*\œ
    | Constant data                                             |
    \*---------------------------------------------------------*/
    usb_buf[0x00] = ARESON_REPORT_ID;
    usb_buf[0x01] = 0x07;
    usb_buf[0x04] = 0xA0;
    usb_buf[0x05] = 0x07;

    /*---------------------------------------------------------*\
    | Set the mode                                              |
    \*---------------------------------------------------------*/
    usb_buf[0x06] = mode_value;

    /*---------------------------------------------------------*\
    | Set the color                                             |
    \*---------------------------------------------------------*/
    usb_buf[0x07] = RGBGetRValue(color);
    usb_buf[0x08] = RGBGetGValue(color);
    usb_buf[0x09] = RGBGetBValue(color);

    /*---------------------------------------------------------*\
    | Set speed if needed                                       |
    \*---------------------------------------------------------*/
    usb_buf[0x0A] = GetSpeedValue(speed, mode_value);

    /*---------------------------------------------------------*\
    | Set brightness if needed                                  |
    \*---------------------------------------------------------*/
    if(mode_value != OFF_MODE_VALUE)
    {
        unsigned char brightness_values[ARESON_BRIGHTNESS_MAX] =
        {
            0x19,  0x32, 0x4B, 0x64, 0x7D, 0x96, 0xAF, 0xC8, 0xE1, 0xFF
        };

        usb_buf[0x0B] = brightness_values[brightness - 1];
    }

    /*---------------------------------------------------------*\
    | Custom CRC - thanks to Vaker for this <3                  |
    \*---------------------------------------------------------*/
    usb_buf[0x0C] = 0x55 - usb_buf[0x06] - usb_buf[0x07] - usb_buf[0x08] - usb_buf[0x09] - usb_buf[0x0A] - usb_buf[0x0B];

    /*---------------------------------------------------------*\
    | Constant data                                             |
    \*---------------------------------------------------------*/
    usb_buf[0x10] = ARESON_PACKET_END;

    /*---------------------------------------------------------*\
    | Send the report                                           |
    \*---------------------------------------------------------*/
    hid_send_feature_report(dev, usb_buf, ARESON_PACKET_SIZE);

    /*---------------------------------------------------------*\
    | Also send the AJAZZ variant packets. Devices with the     |
    | other firmware ignore the report above; sibling firmware  |
    | devices ignore the AJAZZ packets below.                   |
    \*---------------------------------------------------------*/
    SetModeAJAZZ(color, brightness, mode_value);
}

/*-------------------------------------------------------------*\
| AJAZZ variant support                                        |
|                                                              |
| Some Areson devices sold under other brands (AJAZZ AJ139 PRO |
| uses the same VID/PID 25A7:FA7C as Redragon M914) run a      |
| different firmware which ignores the Areson report above.    |
| The packets below were captured from the AJAZZ driver        |
| (HidD_SetFeature on feature report 8):                      |
|                                                              |
|   08 03 ...                                    "begin"       |
|   08 07 00 00 4c 06 <mode> <55-mode> <bright> <55-bright>    |
|        05 50 00 00 00 00                      mode/bright    |
|   08 03 ...                                    "begin"       |
|   08 07 00 00 2c 04 RR GG BB <55-R-G-B> 00 ...   color       |
|                                                              |
| checksum (byte 16) = (0x55 - sum(bytes[0..15])) & 0xFF       |
| bright is 0..255 (Areson brightness 1..10 mapped linearly).  |
| The firmware needs ~400 ms after a mode change before it     |
| accepts a color update for the new mode.                     |
\*-------------------------------------------------------------*/

static unsigned char areson_ajazz_checksum(const unsigned char* usb_buf)
{
    unsigned int sum = 0;

    for(unsigned int idx = 0; idx < 16; idx++)
    {
        sum += usb_buf[idx];
    }

    return((unsigned char)((0x55 - sum) & 0xFF));
}

static unsigned char areson_ajazz_mode_value(unsigned char mode_value)
{
    switch(mode_value)
    {
        case STATIC_MODE_VALUE:
            return(AJAZZ_STATIC_MODE_VALUE);

        case BREATHING_MODE_VALUE:
            return(AJAZZ_BREATHING_MODE_VALUE);

        case RAINBOW_WAVE_MODE_VALUE:
            return(AJAZZ_RAINBOW_WAVE_MODE_VALUE);

        case SPECRTUM_CYCLE_MODE_VALUE:
            return(AJAZZ_SPECTRUM_CYCLE_MODE_VALUE);

        case SINGLE_COLOR_WAVE_MODE_VALUE:
            return(AJAZZ_SINGLE_COLOR_WAVE_MODE_VALUE);

        case BREATHING_COLORFUL_MODE_VALUE:
            return(AJAZZ_COLORFUL_BREATHING_MODE_VALUE);

        default:
            return(0xFF);
    }
}

void AresonController::SendAJAZZPacket(unsigned char* usb_buf)
{
    usb_buf[0x10] = areson_ajazz_checksum(usb_buf);
    hid_send_feature_report(dev, usb_buf, ARESON_PACKET_SIZE);
}

void AresonController::SendAJAZZBegin()
{
    unsigned char usb_buf[ARESON_PACKET_SIZE];

    memset(usb_buf, 0x00, sizeof(usb_buf));
    usb_buf[0x00] = ARESON_REPORT_ID;
    usb_buf[0x01] = 0x03;

    SendAJAZZPacket(usb_buf);
}

void AresonController::SetModeAJAZZ(RGBColor color, unsigned char brightness, unsigned char mode_value)
{
    unsigned char usb_buf[ARESON_PACKET_SIZE];

    /*-----------------------------------------------------*\
    | OFF has its own short packet in the AJAZZ variant     |
    \*-----------------------------------------------------*/
    if(mode_value == OFF_MODE_VALUE)
    {
        memset(usb_buf, 0x00, sizeof(usb_buf));
        usb_buf[0x00] = ARESON_REPORT_ID;
        usb_buf[0x01] = 0x07;
        usb_buf[0x04] = 0x4C;
        usb_buf[0x05] = 0x02;
        usb_buf[0x06] = 0x00;
        usb_buf[0x07] = 0x55;

        SendAJAZZBegin();
        std::this_thread::sleep_for(std::chrono::milliseconds(35));
        SendAJAZZPacket(usb_buf);

        last_mode_value = mode_value;
        return;
    }

    unsigned char ajazz_mode = areson_ajazz_mode_value(mode_value);

    if(ajazz_mode == 0xFF)
    {
        return;
    }

    unsigned char ajazz_brightness = (unsigned char)((brightness * 255) / ARESON_BRIGHTNESS_MAX);

    bool mode_changed       = (mode_value != last_mode_value);
    bool brightness_changed = (ajazz_brightness != last_brightness_value);
    bool color_changed      = (color != last_color);

    if(mode_changed || brightness_changed)
    {
        memset(usb_buf, 0x00, sizeof(usb_buf));
        usb_buf[0x00] = ARESON_REPORT_ID;
        usb_buf[0x01] = 0x07;
        usb_buf[0x04] = 0x4C;
        usb_buf[0x05] = 0x06;
        usb_buf[0x06] = ajazz_mode;
        usb_buf[0x07] = (unsigned char)(0x55 - ajazz_mode);
        usb_buf[0x08] = ajazz_brightness;
        usb_buf[0x09] = (unsigned char)(0x55 - ajazz_brightness);
        usb_buf[0x0A] = 0x05;
        usb_buf[0x0B] = 0x50;

        SendAJAZZBegin();
        std::this_thread::sleep_for(std::chrono::milliseconds(35));
        SendAJAZZPacket(usb_buf);

        last_mode_value       = mode_value;
        last_brightness_value = ajazz_brightness;

        /*-------------------------------------------------*\
        | This firmware needs ~400 ms after a mode change   |
        | before it accepts a color update for the new mode |
        \*-------------------------------------------------*/
        std::this_thread::sleep_for(std::chrono::milliseconds(mode_changed ? 400 : 35));
    }

    if(mode_changed || brightness_changed || color_changed)
    {
        memset(usb_buf, 0x00, sizeof(usb_buf));
        usb_buf[0x00] = ARESON_REPORT_ID;
        usb_buf[0x01] = 0x07;
        usb_buf[0x04] = 0x2C;
        usb_buf[0x05] = 0x04;
        usb_buf[0x06] = RGBGetRValue(color);
        usb_buf[0x07] = RGBGetGValue(color);
        usb_buf[0x08] = RGBGetBValue(color);
        usb_buf[0x09] = (unsigned char)((0x55 - RGBGetRValue(color) - RGBGetGValue(color) - RGBGetBValue(color)) & 0xFF);

        SendAJAZZBegin();
        std::this_thread::sleep_for(std::chrono::milliseconds(35));
        SendAJAZZPacket(usb_buf);

        last_color = color;
    }
}

