/* port: the right stick looks around the car (src/game/Port_OrbitCam.c), and
 * pressing it changes the camera (Player.c). graphics.cfg orbitcam=on|off, the
 * launcher's Settings > Controls (Port_OrbitCamOn, gfx_settings.c); off, the
 * right stick changes the camera itself, as the release has it. */
#ifndef PORT_ORBITCAM_H
#define PORT_ORBITCAM_H

#include "common.h"

struct Player;

/* Whether this player's right stick moves the camera instead of what the
 * controller layout has on it. */
int Port_OrbitStick(const struct Player *player);
/* From Camera_UpdatePosition, once the driving view is worked out: a chase
 * view, turned about `target`, or a view from the car. */
void Port_OrbitChase(Camera *cam, const Vector4 *target);
void Port_OrbitLook(Camera *cam);

#endif
