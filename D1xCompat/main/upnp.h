#ifndef UPNP_H
#define UPNP_H

// Ask the router (UPnP) to forward this UDP port; runs in a thread. Windows only, no-op elsewhere.
void upnp_open_port(int port);
// Call from the main thread: prints the result of upnp_open_port once it is known.
void upnp_poll(void);

#endif
