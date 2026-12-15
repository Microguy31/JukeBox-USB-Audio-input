/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * host_link.h — port série USB de commande (CDC ACM)
 *
 * Sous Linux : /dev/ttyACM0, ou de façon stable
 * /dev/serial/by-id/usb-Microguy31_JukeBoxInput_<numéro de série>-if02.
 * Protocole : voir host_proto.h. Les messages de debug (JBI_LOG) y passent
 * aussi, sous forme d'événements « log ».
 */
#ifndef JBI_HOST_LINK_H
#define JBI_HOST_LINK_H

/* À appeler après tud_init(). */
void host_link_init(void);

/* À appeler en boucle : commandes reçues, événements à envoyer. */
void host_link_task(void);

#endif /* JBI_HOST_LINK_H */
