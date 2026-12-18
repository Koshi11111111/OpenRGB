/*---------------------------------------------------------*\
| RGBController_Areson.cpp                                  |
|                                                           |
|   RGBController for Areson mice                           |
|                                                           |
|   Morgan Guimard (morg)                       29 Jan 2022 |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

/*---------------------------------------------------------*\
| Local fork (ajazz-3-modes): AJAZZ AJ139 PRO / Areson       |
| firmware only implements Steady (0x01), Breathing (0x02)   |
| and Off. The other modes (Rainbow Wave, Spectrum Cycle,    |
| Single Color Wave, Colorful Breathing) are accepted by     |
| OpenRGB's packet format but have no effect on the device   |
| (verified by sniffing the vendor driver), so they are not  |
| exposed here.                                              |
\*---------------------------------------------------------*/

#include <chrono>
#include <thread>
#include "RGBController_Areson.h"

/**------------------------------------------------------------------*\
    @name Areson
    @category Mouse
    @type USB
    @save :x:
    @direct :x:
    @effects :white_check_mark:
    @detectors DetectAresonControllers
    @comment
\*-------------------------------------------------------------------*/

RGBController_Areson::RGBController_Areson(AresonController* controller_ptr)
{
    controller                          = controller_ptr;

    name                                = controller->GetNameString();
    vendor                              = "Areson";
    type                                = DEVICE_TYPE_MOUSE;
    description                         = "Areson mouse";
    location                            = controller->GetDeviceLocation();
    serial                              = controller->GetSerialString();

    mode Static;
    Static.name                         = "Static";
    Static.value                        = STATIC_MODE_VALUE;
    Static.flags                        = MODE_FLAG_HAS_PER_LED_COLOR | MODE_FLAG_HAS_BRIGHTNESS | MODE_FLAG_AUTOMATIC_SAVE;
    Static.color_mode                   = MODE_COLORS_PER_LED;
    Static.brightness_min               = ARESON_BRIGHTNESS_MIN;
    Static.brightness_max               = ARESON_BRIGHTNESS_MAX;
    Static.brightness                   = ARESON_BRIGHTNESS_MAX;
    modes.push_back(Static);

    mode Breathing;
    Breathing.name                      = "Breathing";
    Breathing.value                     = BREATHING_MODE_VALUE;
    Breathing.flags                     = MODE_FLAG_HAS_PER_LED_COLOR | MODE_FLAG_HAS_SPEED | MODE_FLAG_HAS_BRIGHTNESS | MODE_FLAG_AUTOMATIC_SAVE;
    Breathing.color_mode                = MODE_COLORS_PER_LED;
    Breathing.brightness_min            = ARESON_BRIGHTNESS_MIN;
    Breathing.brightness_max            = ARESON_BRIGHTNESS_MAX;
    Breathing.brightness                = ARESON_BRIGHTNESS_MAX;
    /* AJAZZ: predkosc Breathing ma 5 poziomow (bajt 10 pakietu trybu 1..5,
       przechwycone ze sterownika AJAZZ: 01 54, 02 53, 03 52, 04 51, 05 50) */
    Breathing.speed_min                 = ARESON_SPEED_MIN;
    Breathing.speed_max                 = 5;
    Breathing.speed                     = ARESON_SPEED_MIN;
    Breathing.colors.resize(1);
    modes.push_back(Breathing);

    mode OFF;
    OFF.name                            = "Off";
    OFF.value                           = OFF_MODE_VALUE;
    OFF.flags                           = MODE_FLAG_AUTOMATIC_SAVE;
    OFF.color_mode                      = MODE_COLORS_NONE;
    modes.push_back(OFF);

    SetupZones();
}

RGBController_Areson::~RGBController_Areson()
{
    Shutdown();

    delete controller;
}

void RGBController_Areson::SetupZones()
{
    zone new_zone;

    new_zone.name       = "Mouse";
    new_zone.type       = ZONE_TYPE_LINEAR;
    new_zone.leds_min   = 1;
    new_zone.leds_max   = 1;
    new_zone.leds_count = 1;

    zones.emplace_back(new_zone);

    leds.resize(1);

    led new_led;
    new_led.name        = "LED 1";
    leds[0] = new_led;

    SetupColors();
}

void RGBController_Areson::DeviceUpdateLEDs()
{
    DeviceUpdateMode();
}

void RGBController_Areson::DeviceUpdateZoneLEDs(int /*zone*/)
{
    DeviceUpdateMode();
}

void RGBController_Areson::DeviceUpdateSingleLED(int /*led*/)
{
    DeviceUpdateMode();
}

void RGBController_Areson::DeviceUpdateMode()
{
    RGBColor color;

    if(modes[active_mode].flags & MODE_FLAG_HAS_PER_LED_COLOR)
    {
        color = colors[0];
    }
    else
    {
        color = ToRGBColor(0,0,0);
    }

    controller->SetMode(color, modes[active_mode].brightness, modes[active_mode].speed, modes[active_mode].value);
}
