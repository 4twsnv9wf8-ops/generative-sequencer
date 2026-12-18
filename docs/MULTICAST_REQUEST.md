# The multicast entitlement request (for Ableton Link, version 1.1)

Ableton Link finds other Link apps with UDP multicast on the local network. An iOS app needs Apple's
`com.apple.developer.networking.multicast` entitlement to send it, and Apple grants it on request, usually in days to
a couple of weeks. Only the Account Holder can send the request.

**Where:** https://developer.apple.com/contact/request/networking-multicast (signed in with the developer Apple ID).

**Sent:** not yet. Apple answers by email.

| Field | Answer |
|---|---|
| App name | Numerus: Ensemble Composer |
| Bundle ID | studio.numerus.Numerus (the app only; the AUv3 extension, studio.numerus.Numerus.AU, does not need it) |
| Team ID | 9HP52BZKAC |
| App Store link | (once 1.0 is live) |
| Platforms | iPadOS |

**Why the app needs multicast** (paste as is):

> Numerus is a composing and performing app for iPad that sends MIDI to synthesizers. In its next version it
> supports Ableton Link, the industry-standard protocol that keeps music apps on the same local network in tempo and
> in phase with each other (Ableton Live, Koala, Drambo, Loopy Pro and hundreds more). Link discovers other
> Link-enabled apps and exchanges tempo and beat-timing messages with them by UDP multicast on the local network,
> using Ableton's LinkKit SDK, as Ableton's documentation requires for iOS 14 and later. Multicast is used only for
> Link, only while the musician has turned Link on, and only on the local network. No personal data is sent or
> collected, and nothing leaves the local network.

**What it sends and to whom** (if asked):

> Small UDP multicast messages (Ableton Link's discovery and timing protocol) to the Link multicast group on the
> local network, received only by other Link-enabled apps on the same network.

**After Apple grants it:** add to `apple/App/Numerus/Numerus.entitlements`:

```xml
<key>com.apple.developer.networking.multicast</key>
<true/>
```

then archive with `-allowProvisioningUpdates`, which fetches a profile that carries it. Adding it before it is granted
makes signing fail.
