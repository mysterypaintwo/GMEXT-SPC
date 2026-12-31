// SPDX-License-Identifier: MIT
// Copyright (c) 2026 mysterypaint
//
// iOS and tvOS: passes GameMaker's method calls on to gm_api.cpp.
#import "apple.h"
#import <UIKit/UIKit.h>

extern "C" {
double __spc_native_load(const char*, double, double);
double __spc_native_unload();
double __spc_native_start_at(double, double, double);
double __spc_native_start_tick();
double __spc_native_render(char*, double);
double __spc_native_output(double, double, double);
double __spc_native_sfx_play(const char*, double, double, double);
double __spc_native_sfx_stop(double);
double __spc_native_sfx_playing(double);
double __spc_native_sfx_set(double, double, double);
double __spc_native_sfx_set_gain(double);
double __spc_native_set_echo(double);
double __spc_native_set_echo_param(double, double, double);
double __spc_native_echo_param(double);
double __spc_native_set_channel_mute(double, double);
double __spc_native_monitor(char*, double);
double __spc_native_set_gain(double);
double __spc_native_set_normalize(double, double);
double __spc_native_ready();
double __spc_native_normalize_db();
double __spc_native_info_load(const char*, double);
const char* __spc_native_info_string(double);
double __spc_native_info_real(double);
double __spc_native_web_rate();
const char* __spc_native_web_fetch(double);
}

// The game's own sound output has to fall silent while the player is in another app.
static void follow_app_state() {
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        const double suspend = 9; // Output::Suspend in gm_api.cpp
        NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
        [center addObserverForName:UIApplicationWillResignActiveNotification object:nil queue:nil
            usingBlock:^(NSNotification*) { __spc_native_output(suspend, 1, 0); }];
        [center addObserverForName:UIApplicationDidBecomeActiveNotification object:nil queue:nil
            usingBlock:^(NSNotification*) { __spc_native_output(suspend, 0, 0); }];
    });
}

@implementation SPC_Apple

- (double)__spc_native_load:(char*)data arg1:(double)size arg2:(double)loop { return __spc_native_load(data, size, loop); }
- (double)__spc_native_unload { return __spc_native_unload(); }
- (double)__spc_native_start_at:(double)kind arg1:(double)a arg2:(double)b { return __spc_native_start_at(kind, a, b); }
- (double)__spc_native_start_tick { return __spc_native_start_tick(); }
- (double)__spc_native_render:(char*)out arg1:(double)frames { return __spc_native_render(out, frames); }
- (double)__spc_native_output:(double)command arg1:(double)a arg2:(double)b {
    if (command == 0) follow_app_state(); // it is being opened
    return __spc_native_output(command, a, b);
}
- (double)__spc_native_sfx_play:(char*)data arg1:(double)size arg2:(double)channel arg3:(double)gain { return __spc_native_sfx_play(data, size, channel, gain); }
- (double)__spc_native_sfx_stop:(double)effect { return __spc_native_sfx_stop(effect); }
- (double)__spc_native_sfx_playing:(double)effect { return __spc_native_sfx_playing(effect); }
- (double)__spc_native_sfx_set:(double)effect arg1:(double)setting arg2:(double)value { return __spc_native_sfx_set(effect, setting, value); }
- (double)__spc_native_sfx_set_gain:(double)db { return __spc_native_sfx_set_gain(db); }
- (double)__spc_native_set_echo:(double)level { return __spc_native_set_echo(level); }
- (double)__spc_native_set_echo_param:(double)setting arg1:(double)value arg2:(double)enabled { return __spc_native_set_echo_param(setting, value, enabled); }
- (double)__spc_native_echo_param:(double)setting { return __spc_native_echo_param(setting); }
- (double)__spc_native_set_channel_mute:(double)channel arg1:(double)muted { return __spc_native_set_channel_mute(channel, muted); }
- (double)__spc_native_monitor:(char*)out arg1:(double)offset { return __spc_native_monitor(out, offset); }
- (double)__spc_native_set_gain:(double)db { return __spc_native_set_gain(db); }
- (double)__spc_native_set_normalize:(double)enabled arg1:(double)target { return __spc_native_set_normalize(enabled, target); }
- (double)__spc_native_ready { return __spc_native_ready(); }
- (double)__spc_native_normalize_db { return __spc_native_normalize_db(); }
- (double)__spc_native_info_load:(char*)data arg1:(double)size { return __spc_native_info_load(data, size); }
- (double)__spc_native_info_real:(double)field { return __spc_native_info_real(field); }
- (double)__spc_native_web_rate { return __spc_native_web_rate(); }

- (NSString*)__spc_native_info_string:(double)field { return [NSString stringWithUTF8String:__spc_native_info_string(field)] ?: @""; }
- (NSString*)__spc_native_web_fetch:(double)what { return @""; }

@end
