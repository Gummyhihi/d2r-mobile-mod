// Visible wings (Wings v8): flapping wing layer behind the character while
// a wing charm is active in the inventory. Data: dm/host/dm_wings.c
// (dm_wings_view). Art: wingart/wing_t<tier>_<frame>.png in the bundle
// (dm/ios/wingart, folder resource in project.yml).
// Credit: Nguyen The Duc
#pragma once
#import <UIKit/UIKit.h>
// Called every frame from front_ios.m tickTouchControls, same pattern as
// dm_rift_hud_draw: host = the info view, wr = world rect (whole window in
// true fullscreen, else the game view), hide = panel open / front-end page.
void dm_wing_hud_draw(UIView *host, CGRect wr, BOOL hide);
