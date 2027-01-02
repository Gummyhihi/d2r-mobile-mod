// Visible wings (Wings v8, fixed v9/v10). One CALayer inserted at the back
// of the info view (index 0, zPosition 0: a negative zPosition can sink
// it behind the Metal drawable), above the game picture. The host
// publishes tier + player feet/head (normalized) at server-tick rate
// (25 Hz); here the position is smoothed per display frame so the wings
// do not step while walking. Flap: 3 frames (open / half / folded) cycled
// 0-1-2-1; speed from the player mode (run > walk > attack/cast > idle,
// idle holds the half frame with a slow bob). The art has a transparent
// wedge cut out of the middle so the body shows through: the layer is
// drawn over the character but only the wings themselves are visible.
// Hidden while a panel is open (hide from front_ios), on the fullscreen
// map, and whenever no wing charm is active (cube/stash do not count).
// Credit: Nguyen The Duc
#import "dm_wing_hud.h"
#import <QuartzCore/QuartzCore.h>
#include "../../host/dm_wings.h"
#include "../../host/dm_cursor.h"   // dm_ui_map_geom

static UIImage *wing_img(int tier, int frame) {
    static UIImage *img[6][3]; static int tried[6][3];
    if (tier < 1 || tier > 5 || frame < 0 || frame > 2) return nil;
    if (!tried[tier][frame]) {
        tried[tier][frame] = 1;
        NSString *name = [NSString stringWithFormat:@"wing_t%d_%d", tier, frame];
        NSString *p = [NSBundle.mainBundle pathForResource:name ofType:@"png" inDirectory:@"wingart"]
            ?: [NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:
                [NSString stringWithFormat:@"wingart/%@.png", name]];
        img[tier][frame] = p ? [UIImage imageWithContentsOfFile:p] : nil;
        NSLog(@"[wings] art t%d f%d %@", tier, frame, img[tier][frame] ? @"ok" : @"MISSING");
    }
    return img[tier][frame];
}

void dm_wing_hud_draw(UIView *host, CGRect wr, BOOL hide) {
    static CALayer *layer;
    static CGPoint cur; static CGFloat curW; static int curTier;
    dm_wing_view v; memset(&v, 0, sizeof v);
    int tier = dm_wings_view(&v);
    float cell = 0;
    BOOL show = !hide && tier >= 1 && tier <= 5 && dm_ui_map_geom(&cell) != 2
        && v.sx > -0.25f && v.sx < 1.25f && v.sy > -0.25f && v.sy < 1.25f
        && v.hy < v.sy && wr.size.height > 0;
    [CATransaction begin]; [CATransaction setDisableActions:YES];
    if (!layer) {
        layer = [CALayer layer];
        layer.contentsGravity = kCAGravityResizeAspect;
        layer.hidden = YES;
        layer.opacity = 0.97;
        layer.shadowColor = UIColor.blackColor.CGColor;
        layer.shadowOffset = CGSizeMake(0, 2);
        layer.shadowRadius = 3;
        layer.shadowOpacity = 0.55;
        [host.layer insertSublayer:layer atIndex:0];
    }
    if (layer.superlayer != host.layer) [host.layer insertSublayer:layer atIndex:0];
    if (!show) { dm_wings_front_status(hide ? 5 : tier < 1 ? 3 : 4); layer.hidden = YES; curTier = 0; [CATransaction commit]; return; }

    double now = CACurrentMediaTime();
    int mode = v.mode;
    int frame;
    CGFloat bob = 0;
    if (mode == 2 || mode == 3 || mode == 6) {          // walk / run
        static const int seq[4] = { 0, 1, 2, 1 };
        double fps = mode == 2 ? 7.0 : 10.0;
        frame = seq[(int)(now * fps) & 3];
    } else if (mode >= 7 && mode <= 16) {               // attack / cast / hit
        static const int seq[4] = { 0, 1, 2, 1 };
        frame = seq[(int)(now * 8.0) & 3];
    } else {                                            // idle / town stand
        frame = 1;
        bob = (CGFloat)sin(now * 1.6) * wr.size.height * 0.004;
    }
    UIImage *im = wing_img(tier, frame);
    if (!im) { dm_wings_front_status(1); layer.hidden = YES; [CATransaction commit]; return; }

    CGFloat charH = (v.sy - v.hy) * wr.size.height;
    if (charH < wr.size.height * 0.04 || charH > wr.size.height * 0.40)
        charH = wr.size.height * 0.13;                  // projection sanity fallback
    CGFloat wingW = charH * (2.30 + 0.10 * tier);       // T1 2.4x .. T5 2.8x body height
    CGFloat wingH = wingW * im.size.height / im.size.width;
    CGPoint want = CGPointMake(wr.origin.x + v.sx * wr.size.width,
                               wr.origin.y + v.hy * wr.size.height - charH * 0.22 + bob);
    if (curTier != tier || hypot(cur.x - want.x, cur.y - want.y) > wr.size.height * 0.25) {
        cur = want; curW = wingW;                       // snap on equip / teleport
    } else {
        cur.x += (want.x - cur.x) * 0.45;               // smooth 25 Hz publish
        cur.y += (want.y - cur.y) * 0.45;
        curW += (wingW - curW) * 0.45;
        wingH = curW * im.size.height / im.size.width;
    }
    if (curTier != tier)
        NSLog(@"[wings] show tier %d mode %d charH %.0f wing %.0fx%.0f feet %.3f,%.3f head %.3f",
              tier, mode, charH, curW, wingH, v.sx, v.sy, v.hy);
    curTier = tier;
    layer.contents = (id)im.CGImage;
    layer.frame = CGRectMake(cur.x - curW / 2, cur.y, curW, wingH);
    layer.hidden = NO;
    dm_wings_front_status(2);
    [CATransaction commit];
}

// ---- v10 self-drive ----
// v9 on device reported F0 (front end never called the draw): either
// front_ios.m in the repo still lacks the dm_wing_hud_draw call or the
// hud file was stale. So the hud now drives itself: +load starts a
// display link, finds the DmMetalView in the window, and draws into it
// (layer at index 0 = above the Metal picture, below the touch/info
// subviews). Panel-open / out-of-run hiding comes from the host
// (dm_uiscreen_panel / dm_uiscreen_ingame). If front_ios also calls
// dm_wing_hud_draw, both paths share the same static layer harmlessly.
void dm_wings_front_status(int code);
int dm_uiscreen_panel(void);
int dm_uiscreen_ingame(void);
@interface DmWingDriver : NSObject
@end
@implementation DmWingDriver
+ (void)load {
    dispatch_async(dispatch_get_main_queue(), ^{
        static DmWingDriver *d;
        d = [DmWingDriver new];
        CADisplayLink *l = [CADisplayLink displayLinkWithTarget:d selector:@selector(tick:)];
        [l addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
        NSLog(@"[wings] v10 self-drive on");
    });
}
- (UIView *)findGameView:(UIView *)v {
    if ([NSStringFromClass(v.class) containsString:@"DmMetalView"]) return v;
    for (UIView *sub in v.subviews) {
        UIView *r = [self findGameView:sub];
        if (r) return r;
    }
    return nil;
}
- (void)tick:(CADisplayLink *)l {
    UIWindow *win = nil;
    for (UIScene *sc in UIApplication.sharedApplication.connectedScenes) {
        if (![sc isKindOfClass:UIWindowScene.class]) continue;
        for (UIWindow *w in ((UIWindowScene *)sc).windows)
            if (w.isKeyWindow) win = w;
        if (!win) win = ((UIWindowScene *)sc).windows.firstObject;
    }
    if (!win) return;
    UIView *game = [self findGameView:win];
    if (!game) { dm_wings_front_status(6); return; }   // F6 = game view not found
    dm_wing_hud_draw(game, game.bounds, dm_uiscreen_panel() || !dm_uiscreen_ingame());
}
@end
