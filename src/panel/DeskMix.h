// The Mix view in the "desk" look (Desk.h; a trial): included inside MixView's implementation. Same controls, same clicks, another arrangement, after M-Audio's panel:
// tabs on the console, meter / pan / S M / fader / name strip / link, the effect sends in a row of their own, the effect along the bottom, master and return on the right.
// Rows of a strip count from _st to the fader (…Y), then from the fader's bottom (…B).
static const CGFloat kDMargin = 8, kDGap = 5, kDRightW = 184, kDStripW = 60, kDTop = 34, kDTitle = 24, kDMeterY = 20, kDMeterH = 114, kDPanY = 160, kDPanTextY = 180, kDKeysY = 196, kDFaderY = 222,
                     kDLevelB = 11, kDNameB = 34, kDLinkB = 53, kDPlateB = 79, kDSendB = 126, kDSendTextB = 148, kDStripB = 165, kDEffectH = 58;
static const CGFloat kDFixed = kDTop + kDTitle + kDFaderY + kDStripB + kDGap + kDEffectH + kDMargin;

- (CGFloat)deskWidth:(CGFloat)w { return 2 * kDMargin + 12 + [self strips] * w + [self gaps] + 14 + kDRightW; }
- (void)deskGeometry {
    const NSSize b = self.bounds.size; _faderH = std::max(b.height - kDFixed, kMinFader); _st = kDTop + kDTitle; const CGFloat fb = _st + kDFaderY + _faderH, rx = b.width - kDMargin - kDRightW;
    _panel = NSMakeRect(kDMargin, kDTop, std::max<CGFloat>(0, rx - 14 - kDMargin), fb + kDPlateB - kDTop); _master = NSMakeRect(rx, kDTop, kDRightW, _panel.size.height);
    _sends = NSMakeRect(kDMargin, NSMaxY(_panel) + kDGap, _panel.size.width, kDStripB - kDPlateB - kDGap); _fx = NSMakeRect(kDMargin, NSMaxY(_sends) + kDGap, _panel.size.width, kDEffectH);
    _return = NSMakeRect(rx, _sends.origin.y, kDRightW, NSMaxY(_fx) - _sends.origin.y);
    const int n = [self strips]; const CGFloat room = _panel.size.width - 12 - [self gaps]; _sw = n ? std::max(kMinStripW, std::min<CGFloat>(84, std::floor(room / n))) : kDStripW; _x0 = _panel.origin.x + 6 + std::max<CGFloat>(0, std::floor((room - n * _sw) / 2));
}
- (NSRect)deskMenu { return NSMakeRect(_fx.origin.x + 64, _fx.origin.y + 16, _fx.size.width < 760 ? 96 : 122, 26); }
- (NSRect)deskFader:(int)i { return NSMakeRect(std::round([self stripX:i] + _sw / 2) - 23, _st + kDFaderY, 32, _faderH); }
- (NSRect)deskReturnMeter:(int)ch { return NSMakeRect(NSMidX(_return) - 72, _return.origin.y + 26 + 8 * ch, 144, 6); }
- (NSRect)deskMasterFader { return NSMakeRect(_master.origin.x + 34, _st + 150, 32, _st + kDFaderY + _faderH - _st - 150); }

- (void)deskControls {
    CGFloat tx = kDMargin; for (int p = 0; p < int(_mix.mixes.size()); p++) { const CGFloat w = std::max<CGFloat>(104, width([self pairName:p], font(12, NSFontWeightSemibold)) + 30); _ctls.push_back({kTab, p, NSMakeRect(tx, 7, w, kDTop - 7)}); tx += w + 2; }
    const CGFloat st = _st, fb = st + kDFaderY + _faderH;
    for (int i = 0; i < [self strips]; i++) {
        const CGFloat x = [self stripX:i], cx = std::round(x + _sw / 2);
        _ctls.push_back({kPeak, i, NSMakeRect(x, st + 2, _sw, 13)}); _ctls.push_back({kPan, i, NSMakeRect(cx - 18, st + kDPanY - 18, 36, 36)});
        _ctls.push_back({kSolo, i, NSMakeRect(cx - 23, st + kDKeysY, 21, 21)}); _ctls.push_back({kMute, i, NSMakeRect(cx + 2, st + kDKeysY, 21, 21)});
        _ctls.push_back({kFader, i, [self deskFader:i]}); _ctls.push_back({kLevelBox, i, NSMakeRect(cx - 20, fb + kDLevelB, 40, 18)}); _ctls.push_back({kSend, i, NSMakeRect(cx - 18, fb + kDSendB - 18, 36, 36)});
        if ([self firstOfPair:i] == i && [self hasPartner:i]) _ctls.push_back({kLink, i, NSMakeRect(x + _sw - 14, fb + kDLinkB, 28, 22)});
    }
    const CGFloat mx = _master.origin.x, mw = _master.size.width; _ctls.push_back({kBalance, 0, NSMakeRect(mx + 28, st + 8, 44, 44)}); _ctls.push_back({kWidth, 0, NSMakeRect(mx + mw - 72, st + 8, 44, 44)});
    const CGFloat bw = (mw - 28 - 8) / 3; _ctls.push_back({kMuteL, 0, NSMakeRect(mx + 14, st + 88, bw, 21)}); _ctls.push_back({kMuteR, 0, NSMakeRect(mx + 18 + bw, st + 88, bw, 21)}); _ctls.push_back({kSwap, 0, NSMakeRect(mx + 22 + 2 * bw, st + 88, bw, 21)});
    _ctls.push_back({kMuteBoth, 0, NSMakeRect(mx + 14, st + 114, mw - 28, 22)}); _ctls.push_back({kMaster, 0, [self masterFader]});
    const CGFloat a = NSMaxX([self deskMenu]) + 6, z = NSMaxX(_fx) - 202, cw = (z - a) / 3; int k = 0; for (Kind f : {kFxDuration, kFxFeedback, kFxVolume}) _ctls.push_back({f, 0, NSMakeRect(a + cw * k++ + std::min(cw - 42, cw / 2 + 12), NSMidY(_fx) - 18, 36, 36)});
    _ctls.push_back({kSendPos, 0, NSMakeRect(NSMaxX(_fx) - 200, NSMidY(_fx) - 12, 190, 24)});
    if (_pair < _info.returnMixes) _ctls.push_back({kReturn, 0, NSMakeRect(NSMidX(_return) - 24, _return.origin.y + 50, 48, 48)});
}

// Everything that stays as it is while the user works: plates, tabs, titles, scales, wells and name strips, in one picture made when the layout, the tab or a
// name changes. A redraw copies the piece it needs from it and draws knobs, caps, keys and numbers on top.
- (void)deskStill {
    const int n = [self strips]; const CGFloat st = _st, sw = _sw, fb = st + kDFaderY + _faderH, xd = [self stripX:_info.inputs], xm = NSMaxX(_panel) + 7, mx = _master.origin.x, mw = _master.size.width; const bool lostPair = [self pairLost:_pair];
    NSFont *small = font(10.5, NSFontWeightMedium), *head = font(11, NSFontWeightSemibold); const unsigned ink = 0x1e2e4e6; fill(self.bounds, kGround);
    for (NSRect r : {_panel, _master, _sends, _fx, _return}) desk::plate(r);
    for (auto& c : _ctls) if (c.kind == kTab) desk::tab(c.r, [self pairName:c.index], c.index == _pair, [self pairLost:c.index]);
    desk::engraved(@"INPUTS", NSMakeRect([self stripX:0], kDTop + 3, _info.inputs * sw, kDTitle - 5), head, ink, 1, 0.8); desk::engraved(@"FROM THE MAC", NSMakeRect(xd, kDTop + 3, _info.daw * sw, kDTitle - 5), head, ink, 1, 0.8);
    desk::engraved([NSString stringWithFormat:@"MASTER · %@", [self pairName:_pair].uppercaseString], NSMakeRect(mx + 6, kDTop + 3, mw - 12, kDTitle - 5), head, ink, 1, 0.8);
    desk::ledge(_panel.origin.x + 1, NSMaxX(_panel) - 1, st - 2); desk::ledge(mx + 1, NSMaxX(_master) - 1, st - 2);
    for (int i = 0; i < n; i++) {
        const CGFloat x = [self stripX:i], cx = std::round(x + sw / 2); const bool daw = [self isDaw:i], lost = lostPair || [self stripLost:i];
        if (i != n - 1 && i != _info.inputs - 1) { const CGFloat k = [self firstOfPair:i] == i ? 0.55 : 1; desk::groove(x + sw - 1, st, fb + kDNameB, k); desk::groove(x + sw - 1, _sends.origin.y + 20, NSMaxY(_sends) - 2, k); }
        desk::meterWell([self stripMeter:i]); if (lost) text(@"−∞", NSMakeRect(x, st + 2, sw, 13), digits(10), kMuted);
        desk::faderScale([self deskFader:i], daw, std::min<CGFloat>(18, sw / 2 - 3)); desk::recess(NSMakeRect(cx - 20, fb + kDLevelB, 40, 18)); desk::scribble(NSMakeRect(x, fb + kDNameB, sw, 17), [self stripName:i], (_mix.inputsOff && !daw) || lost);
    }
    desk::titleBar(NSMakeRect([self stripX:0], _sends.origin.y + 3, _info.inputs * sw, 15), @"Input effect sends"); desk::titleBar(NSMakeRect(xd, _sends.origin.y + 3, _info.daw * sw, 15), @"Mac effect sends");
    desk::pillar(xd - 8, kDTop + 6, NSMaxY(_sends) - 6); desk::pillar(xm, kDTop + 6, NSMaxY(_fx) - 4);
    desk::engraved(@"Balance", NSMakeRect(mx + 10, st + 56, 80, 13), small); desk::engraved(@"Width", NSMakeRect(mx + mw - 90, st + 56, 80, 13), small);
    const NSRect f = [self masterFader]; desk::faderScale(f, false, 18); desk::recess(NSMakeRect(NSMidX(f) - 30, fb + kDLevelB, 60, 18)); desk::scribble(NSMakeRect(mx + 4, fb + kDNameB, mw - 8, 17), [self pairName:_pair], lostPair);
    desk::recess(NSInsetRect(NSUnionRect([self masterMeter:0], [self masterMeter:1]), -3, -3), 0x060707, 3); for (int ch = 0; ch < 2; ch++) desk::leds([self masterMeter:ch], false, false);
    desk::engraved(@"EFFECT", NSMakeRect(_fx.origin.x + 12, _fx.origin.y, 54, _fx.size.height), head, ink, 0, 0.5); desk::key([self deskMenu], @"", false, 0, small); desk::titleBar(NSMakeRect(_return.origin.x + 4, _return.origin.y + 3, _return.size.width - 8, 15), @"Effect return");
    for (auto& c : _ctls) {
        if (c.kind == kReturn) { desk::recess(NSMakeRect(NSMidX(c.r) - 30, NSMaxY(c.r) + 14, 60, 18)); desk::recess(NSInsetRect(NSUnionRect([self deskReturnMeter:0], [self deskReturnMeter:1]), -3, -3), 0x060707, 3); for (int ch = 0; ch < 2; ch++) desk::ledsAcross([self deskReturnMeter:ch], false); }
        if ([self isFx:c.kind]) desk::engraved(c.kind == kFxDuration ? @"Duration" : c.kind == kFxFeedback ? @"Feedback" : @"Volume", NSMakeRect(NSMidX(c.r) - 82, NSMidY(c.r) - 14, 58, 14), small, 0x1d4d6d8, 2);
    }
}
- (void)deskGround:(NSRect)dirty {
    const CGFloat scale = self.window ? self.window.backingScaleFactor : 1; const NSSize s = self.bounds.size;
    NSMutableString* k = [NSMutableString stringWithFormat:@"%g %g %g %d %d %d %d %d %d ", s.width, s.height, scale, _pair, _info.inputs, _info.daw, _m.inputsOff, _m.dawOff, _m.outputsOff]; [k appendFormat:@"%d ", _mix.inputsOff];
    for (int p = 0; p < int(_mix.mixes.size()); p++) [k appendFormat:@"%@|", [self pairName:p]]; for (int i = 0; i < [self strips]; i++) [k appendFormat:@"%@|", [self stripName:i]];
    if (!_still || ![k isEqualToString:_stillKey]) {
        NSBitmapImageRep* b = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr pixelsWide:NSInteger(std::ceil(s.width * scale)) pixelsHigh:NSInteger(std::ceil(s.height * scale)) bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSCalibratedRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
        b = [b bitmapImageRepByRetaggingWithColorSpace:NSColorSpace.sRGBColorSpace]; CGContextRef c = [NSGraphicsContext graphicsContextWithBitmapImageRep:b].CGContext; CGContextSaveGState(c); CGContextTranslateCTM(c, 0, b.pixelsHigh); CGContextScaleCTM(c, scale, -scale);
        [NSGraphicsContext saveGraphicsState]; NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:c flipped:YES]; [self deskStill]; [NSGraphicsContext restoreGraphicsState]; CGContextRestoreGState(c);
        b.size = s; _still = [[NSImage alloc] initWithSize:s]; [_still addRepresentation:b]; _stillKey = k;
    }
    const NSRect d = NSIntersectionRect(NSIntegralRect(dirty), self.bounds); [_still drawInRect:d fromRect:NSMakeRect(d.origin.x, s.height - NSMaxY(d), d.size.width, d.size.height) operation:NSCompositingOperationCopy fraction:1 respectFlipped:YES hints:nil];
}

- (void)deskDraw:(NSRect)dirty {
    [self deskGround:dirty];
    auto wanted = [&](NSRect r) { return bool([self needsToDrawRect:r]); }; const ft::Mix::Output& o = _mix.mixes[size_t(_pair)]; bool anySolo = false; for (auto& s : o.sources) anySolo = anySolo || s.solo;
    const CGFloat st = _st, sw = _sw, fb = st + kDFaderY + _faderH; const bool lostPair = [self pairLost:_pair]; const unsigned white = 0x1e6e9e4; NSFont* value = digits(10.5, NSFontWeightMedium);
    auto side = [](double v) { return std::fabs(v) < 0.005 ? @"C" : [NSString stringWithFormat:@"%@%.0f", v < 0 ? @"L" : @"R", std::fabs(v) * 100]; };
    auto pan = [&](NSPoint c, CGFloat r, double v) { const CGFloat a = v * 135; desk::knob(c, r, std::min(0.0, a), std::max(0.0, a), a, true); };
    auto pot = [&](NSPoint c, CGFloat r, double f, bool on) { const CGFloat a = -135 + 270 * f; desk::knob(c, r, -135, a, a, on); };

    for (int i = 0; i < [self strips]; i++) {
        if (!wanted([self stripRect:i])) continue;
        const CGFloat x = [self stripX:i], cx = std::round(x + sw / 2); const auto& src = o.sources[size_t([self sourceOfStrip:i])]; const bool silent = _mix.inputsOff && ![self isDaw:i];
        if (wanted([self strip:i band:0])) {
            pan(NSMakePoint(cx, st + kDPanY), 13, src.pan); text(side(src.pan), NSMakeRect(x, st + kDPanTextY, sw, 12), digits(9), kMuted);
            desk::letterKey(NSMakeRect(cx - 23, st + kDKeysY, 21, 21), @"S", src.solo, 0xffd23a); desk::letterKey(NSMakeRect(cx + 2, st + kDKeysY, 21, 21), @"M", src.mute, 0xff5a36);
        }
        if (wanted([self strip:i band:1])) {
            desk::faderCap([self deskFader:i], src.level, _dragging && _drag.kind == kFader && _drag.index == i);
            text(dbText(src.level), NSMakeRect(cx - 20, fb + kDLevelB, 40, 18), value, src.level > 0.04 ? 0x1ffb93a : !src.mute && !(anySolo && !src.solo) && !silent ? white : 0x17d8082);
        }
        if (wanted([self strip:i band:2])) {
            const double send = _mix.mixes[0].sources[size_t([self sourceOfStrip:i])].send; pot(NSMakePoint(cx, fb + kDSendB), 12, posOf(send), send > -127); text(dbText(send), NSMakeRect(x, fb + kDSendTextB, sw, 12), digits(9), send > -127 ? 0x19be87a : kMuted);
        }
        if (lostPair || [self stripLost:i]) { desk::paint(NSMakeRect(x + 2, st, sw - 4, fb + kDNameB - st), 0x3b3d3f, 0.7); desk::paint(NSMakeRect(x + 2, _sends.origin.y + 20, sw - 4, _sends.size.height - 24), 0x3b3d3f, 0.7); }
    }
    for (auto& c : _ctls) if (c.kind == kLink && wanted(NSMakeRect(c.r.origin.x - sw / 2, c.r.origin.y - 6, c.r.size.width + sw, c.r.size.height + 12))) desk::linkKey(c.r, [self isLinked:c.index in:_mix], sw / 2);

    if (wanted(_master)) {
        const CGFloat mx = _master.origin.x, mw = _master.size.width; NSFont* small = font(10.5, NSFontWeightMedium); pan(NSMakePoint(mx + 50, st + 30), 17, o.balance); pot(NSMakePoint(mx + mw - 50, st + 30), 17, o.width, true);
        text(side(o.balance), NSMakeRect(mx + 10, st + 69, 80, 12), digits(9.5), kMuted); text([NSString stringWithFormat:@"%.0f%%", o.width * 100], NSMakeRect(mx + mw - 90, st + 69, 80, 12), digits(9.5), kMuted);
        for (auto& c : _ctls) {
            if (c.kind == kMuteL) desk::key(c.r, @"Mute L", o.muteL, 0xff5a36, small); if (c.kind == kMuteR) desk::key(c.r, @"Mute R", o.muteR, 0xff5a36, small);
            if (c.kind == kSwap) desk::key(c.r, @"Swap", o.swap, 0xffb93a, small); if (c.kind == kMuteBoth) desk::key(c.r, @"MUTE", o.muteL && o.muteR, 0xff5a36, font(11, NSFontWeightBold));
        }
        const NSRect f = [self masterFader]; desk::faderCap(f, o.level, _dragging && _drag.kind == kMaster); text([NSString stringWithFormat:@"%@ dB", dbText(o.level)], NSMakeRect(NSMidX(f) - 30, fb + kDLevelB, 60, 18), value, white);
        if (lostPair) desk::paint(NSMakeRect(mx + 2, st, mw - 4, fb + kDNameB - st), 0x3b3d3f, 0.7);
    }
    if (wanted(_fx) || wanted(_return)) for (auto& c : _ctls) {
        const NSPoint p = NSMakePoint(NSMidX(c.r), NSMidY(c.r));
        if ([self isFx:c.kind]) { const double v = c.kind == kFxDuration ? _mix.fxDuration : c.kind == kFxFeedback ? _mix.fxFeedback : _mix.fxVolume; pot(p, 13, v, true); text([NSString stringWithFormat:@"%.0f%%", v * 100], NSMakeRect(p.x - 82, p.y, 58, 14), digits(9.5), kMuted, 2); }
        if (c.kind == kReturn) { pot(p, 19, posOf(o.returnLevel), o.returnLevel > -127 && !lostPair); text([NSString stringWithFormat:@"%@ dB", dbText(o.returnLevel)], NSMakeRect(p.x - 30, NSMaxY(c.r) + 14, 60, 18), value, white); }
        if (c.kind != kSendPos) continue; const bool post = _mix.sendsAfterFader; const NSRect t = NSMakeRect(p.x - 21, p.y - 9, 42, 18); desk::toggle(t, post);
        text(@"PRE FADER", NSMakeRect(c.r.origin.x, c.r.origin.y, NSMinX(t) - 6 - c.r.origin.x, c.r.size.height), font(9.5, NSFontWeightBold), post ? 0x18a8d90 : 0x1f0f2ee, 2);
        text(@"POST FADER", NSMakeRect(NSMaxX(t) + 6, c.r.origin.y, NSMaxX(c.r) - NSMaxX(t) - 6, c.r.size.height), font(9.5, NSFontWeightBold), post ? 0x1f0f2ee : 0x18a8d90, 0);
    }
}
