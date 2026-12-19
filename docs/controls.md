# Controls

Open **Settings → Controls** to configure buttons and touch input. The available
options depend on the device.

- **Home button gestures** opens the existing gesture assignments.
- **Power button** contains **Short click** and **Double click**.
- **Front buttons** contains remapping, orientation, Back behavior, and the two
  long-press settings at the bottom.
- **Side buttons** contains the reader layout, orientation, and page-turn long press.
- **Taps and gestures** contains **Touch controls while reading** and the page/menu gestures.
- **Edge light slides** is a row in the Controls list itself, not in a group. It is
  shown only on devices with touch and a frontlight.

On OnePage, the front buttons are Back, Left, Right, and Confirm from left to
right. The remapping preview follows this order.

**Page turn long press** is shared by Front buttons and Side buttons. Changing it
in either group changes the same setting.

**Double click** offers the same actions as **Short click**, plus **Frontlight**
to toggle the light on devices that have one. It is not offered where the power
button is also Confirm. It defaults to Frontlight on X4 Pro and EEGO A4 and to
Ignore elsewhere. With a double-click action enabled, a single
click waits up to half a second before its action runs. A double click runs only
its assigned action. Set Double click to **Ignore** to remove this wait.
Reader actions such as page turn and footnotes apply while reading. Sleep,
screen refresh, Confirm, and the frontlight retain their usual behavior.

On X4 Pro, set **Home button gestures → Tap → Browse Files** to return from
a reading page to the folder containing the current book. You can also assign
Browse Files to Double Tap or Long Press. These assignments apply while reading;
the default Tap action remains Home. Set Double Tap to Ignore if you want a
single tap to act without waiting for a possible second tap.

## Edge light slides

**Edge light slides** lets you change the frontlight by dragging along the edge
of the screen. It is off by default.

When it is on, start a drag inside the edge band (the outer 8% of the screen
width) and move your finger up or down:

- **Left edge:** brightness. Up is brighter, down is dimmer.
- **Right edge:** warmth. Up is warmer, down is less warm. This works only on a
  light with warmth control. Without it, the right edge is not used and a drag
  there works as usual.

The light changes while you drag. The new level is saved once, when you lift
your finger. The drag must move at least 4% of the screen height and be mostly
vertical. A mostly horizontal drag is not a slide, so the Back swipe still works.

- A slide does not start while the light is off.
- While you drag brightness, reaching 0 turns the light off and keeps the last
  lit level. Moving back up turns it on. If **Slide Switch** is set to control the
  frontlight, brightness stops at the lowest level and the light stays on.
- While a slide is active, the screen gets no touch from it. It is not also a
  tap, a page turn or a swipe.
- Slides are off in the Control Center, clip selection, the on-screen keyboard
  and the USB drive screens.
- With the setting on, a drag that starts in a corner of the edge band sets the
  light. An up-drag from a bottom corner does not go Home, and a down-drag from a
  top corner does not open the Control Center or the reader menu. To use those gestures, start
  them away from the edge band.

There is no on-screen indicator. You cannot set the slides one by one: turn off
**Edge light slides** to get the normal gestures back.
