/* Minimal UPnP client: asks the router to forward our UDP game port, so players behind a
 * router can host without a manual port forward. Windows only. The router talk runs in a
 * thread; upnp_poll() (main thread) prints the result. */
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "console.h"
#include "upnp.h"

enum { ST_IDLE, ST_BUSY, ST_OK, ST_NOROUTER, ST_REFUSED };

static volatile LONG upnp_state = ST_IDLE;
static volatile LONG upnp_shown = 1;
static int map_port;
static char gw_host[64], ctl_host[64], ctl_path[256], svc[96], local_ip[32];
static unsigned short gw_port, ctl_port;
static int exit_hooked;

static const char *ci_find(const char *h, const char *n)
{
	size_t l = strlen(n);
	for (; *h; h++)
		if (!_strnicmp(h, n, l))
			return h;
	return NULL;
}

// Splits "http://host[:port]/path" into host, port, path. Returns 0 on success.
static int split_url(const char *u, char *host, int hsz, unsigned short *port, char *path, int psz)
{
	const char *p = u, *e;
	int n;

	if (!_strnicmp(p, "http://", 7))
		p += 7;
	for (e = p; *e && *e != ':' && *e != '/' && *e != '\r' && *e != '\n' && *e != ' '; e++) ;
	n = (int)(e - p);
	if (n <= 0 || n >= hsz)
		return -1;
	memcpy(host, p, n);
	host[n] = 0;
	*port = 80;
	if (*e == ':')
		*port = (unsigned short)atoi(e + 1), e = strchr(e, '/');
	if (!e || *e != '/')
		e = "/";
	for (n = 0; e[n] && e[n] != '\r' && e[n] != '\n' && e[n] != ' '; n++) ;
	if (n >= psz)
		return -1;
	memcpy(path, e, n);
	path[n] = 0;
	return 0;
}

// One HTTP request over TCP; the whole reply (headers and body) goes into out. Returns bytes read or -1.
static int http(const char *host, unsigned short port, const char *req, char *out, int osz)
{
	SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
	struct sockaddr_in a;
	DWORD to = 3000;
	u_long nb = 1, b = 0;
	fd_set w;
	struct timeval tv = { 3, 0 };
	int n, tot = 0;

	if (s == INVALID_SOCKET)
		return -1;
	memset(&a, 0, sizeof(a));
	a.sin_family = AF_INET;
	a.sin_port = htons(port);
	a.sin_addr.s_addr = inet_addr(host);
	ioctlsocket(s, FIONBIO, &nb);
	connect(s, (struct sockaddr *)&a, sizeof(a));
	FD_ZERO(&w);
	FD_SET(s, &w);
	if (select(0, NULL, &w, NULL, &tv) <= 0)
	{
		closesocket(s);
		return -1;
	}
	ioctlsocket(s, FIONBIO, &b);
	setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (char *)&to, sizeof(to));
	setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (char *)&to, sizeof(to));
	if (send(s, req, (int)strlen(req), 0) <= 0)
	{
		closesocket(s);
		return -1;
	}
	while (tot < osz - 1 && (n = recv(s, out + tot, osz - 1 - tot, 0)) > 0)
		tot += n;
	out[tot] = 0;
	closesocket(s);
	return tot;
}

// SSDP search for the router; fills gw_host/gw_port and the description URL path
static int discover(char *dpath, int dsz)
{
	static const char msg[] = "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\n"
		"ST: urn:schemas-upnp-org:device:InternetGatewayDevice:1\r\n\r\n";
	SOCKET s = socket(AF_INET, SOCK_DGRAM, 0);
	struct sockaddr_in a;
	DWORD to = 2000;
	char buf[2048];
	int tries, n;
	const char *loc;

	if (s == INVALID_SOCKET)
		return -1;
	setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (char *)&to, sizeof(to));
	memset(&a, 0, sizeof(a));
	a.sin_family = AF_INET;
	a.sin_port = htons(1900);
	a.sin_addr.s_addr = inet_addr("239.255.255.250");
	for (tries = 0; tries < 3; tries++)
	{
		sendto(s, msg, (int)sizeof(msg) - 1, 0, (struct sockaddr *)&a, sizeof(a));
		n = recv(s, buf, sizeof(buf) - 1, 0);
		if (n <= 0)
			continue;
		buf[n] = 0;
		loc = ci_find(buf, "\r\nLOCATION:");
		if (!loc)
			continue;
		for (loc += 11; *loc == ' '; loc++) ;
		if (!split_url(loc, gw_host, sizeof(gw_host), &gw_port, dpath, dsz))
		{
			closesocket(s);
			return 0;
		}
	}
	closesocket(s);
	return -1;
}

// Our LAN address as the router sees it: connect a UDP socket toward it and read the local end
static int find_local_ip(void)
{
	SOCKET s = socket(AF_INET, SOCK_DGRAM, 0);
	struct sockaddr_in a, me;
	int l = sizeof(me);

	if (s == INVALID_SOCKET)
		return -1;
	memset(&a, 0, sizeof(a));
	a.sin_family = AF_INET;
	a.sin_port = htons(gw_port ? gw_port : 80);
	a.sin_addr.s_addr = inet_addr(gw_host);
	if (connect(s, (struct sockaddr *)&a, sizeof(a)) || getsockname(s, (struct sockaddr *)&me, &l))
	{
		closesocket(s);
		return -1;
	}
	snprintf(local_ip, sizeof(local_ip), "%s", inet_ntoa(me.sin_addr));
	closesocket(s);
	return 0;
}

// Reads the router's description and finds the WAN connection service and its control URL
static int read_description(const char *dpath)
{
	static char body[24576];
	char req[400];
	const char *t, *c, *e;
	int n;

	snprintf(req, sizeof(req), "GET %s HTTP/1.1\r\nHost: %s:%u\r\nConnection: close\r\n\r\n", dpath, gw_host, gw_port);
	if (http(gw_host, gw_port, req, body, sizeof(body)) <= 0)
		return -1;
	t = ci_find(body, "urn:schemas-upnp-org:service:WANIPConnection:");
	if (!t)
		t = ci_find(body, "urn:schemas-upnp-org:service:WANPPPConnection:");
	if (!t)
		return -1;
	for (e = t; *e && *e != '<'; e++) ;
	if ((size_t)(e - t) >= sizeof(svc))
		return -1;
	memcpy(svc, t, e - t);
	svc[e - t] = 0;
	c = ci_find(t, "<controlURL>");
	if (!c)
		return -1;
	c += 12;
	e = strchr(c, '<');
	if (!e || e - c >= (int)sizeof(ctl_path) - 1)
		return -1;
	snprintf(req, sizeof(req), "%.*s", (int)(e - c), c);
	if (!_strnicmp(req, "http://", 7))
		return split_url(req, ctl_host, sizeof(ctl_host), &ctl_port, ctl_path, sizeof(ctl_path));
	snprintf(ctl_host, sizeof(ctl_host), "%s", gw_host);
	ctl_port = gw_port;
	snprintf(ctl_path, sizeof(ctl_path), "%s%s", req[0] == '/' ? "" : "/", req);
	return 0;
}

// Sends one SOAP action to the router. Returns 1 if it answered HTTP 200.
static int soap(const char *action, const char *args)
{
	static char body[2048], req[3072], rep[2048];
	int bl;

	bl = snprintf(body, sizeof(body),
		"<?xml version=\"1.0\"?><s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
		"s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body><u:%s xmlns:u=\"%s\">%s</u:%s></s:Body></s:Envelope>",
		action, svc, args, action);
	snprintf(req, sizeof(req),
		"POST %s HTTP/1.1\r\nHost: %s:%u\r\nContent-Type: text/xml; charset=\"utf-8\"\r\nContent-Length: %d\r\n"
		"SOAPAction: \"%s#%s\"\r\nConnection: close\r\n\r\n%s",
		ctl_path, ctl_host, ctl_port, bl, svc, action, body);
	if (http(ctl_host, ctl_port, req, rep, sizeof(rep)) <= 0)
		return 0;
	return strstr(rep, " 200 ") != NULL;
}

static void upnp_remove(void)
{
	char args[160];

	if (map_port && upnp_state == ST_OK)
	{
		snprintf(args, sizeof(args), "<NewRemoteHost></NewRemoteHost><NewExternalPort>%d</NewExternalPort><NewProtocol>UDP</NewProtocol>", map_port);
		soap("DeletePortMapping", args);
	}
}

static DWORD WINAPI upnp_thread(LPVOID unused)
{
	char dpath[256], args[512];
	int port = map_port, lease;

	(void)unused;
	if (discover(dpath, sizeof(dpath)) || find_local_ip() || read_description(dpath))
	{
		upnp_state = ST_NOROUTER;
		upnp_shown = 0;
		return 0;
	}
	// Some routers refuse a permanent mapping, so retry with a timed one
	for (lease = 0; lease <= 86400; lease = lease ? 999999 : 86400)
	{
		snprintf(args, sizeof(args),
			"<NewRemoteHost></NewRemoteHost><NewExternalPort>%d</NewExternalPort><NewProtocol>UDP</NewProtocol>"
			"<NewInternalPort>%d</NewInternalPort><NewInternalClient>%s</NewInternalClient><NewEnabled>1</NewEnabled>"
			"<NewPortMappingDescription>Descent</NewPortMappingDescription><NewLeaseDuration>%d</NewLeaseDuration>",
			port, port, local_ip, lease);
		if (soap("AddPortMapping", args))
		{
			upnp_state = ST_OK;
			upnp_shown = 0;
			return 0;
		}
	}
	upnp_state = ST_REFUSED;
	upnp_shown = 0;
	return 0;
}

void upnp_open_port(int port)
{
	HANDLE h;

	if (upnp_state == ST_BUSY || (upnp_state == ST_OK && map_port == port))
		return;
	if (upnp_state == ST_OK)
		upnp_remove();
	map_port = port;
	upnp_state = ST_BUSY;
	if (!exit_hooked)
	{
		exit_hooked = 1;
		atexit(upnp_remove);
	}
	h = CreateThread(NULL, 0, upnp_thread, NULL, 0, NULL);
	if (h)
		CloseHandle(h);
	else
		upnp_state = ST_IDLE;
}

// Main thread: print the result once, in the telemetry colors (green status, red failure)
void upnp_poll(void)
{
	if (upnp_shown)
		return;
	upnp_shown = 1;
	if (upnp_state == ST_OK)
		con_printf(CON_NET_STATUS, "\033[32mUPnP: router opened UDP port %d to %s\033[0m\n", map_port, local_ip);
	else if (upnp_state == ST_REFUSED)
		con_printf(CON_NET_DEALLOC, "\033[32mUPnP: router \033[31mREFUSED\033[32m the port mapping for UDP %d\033[0m\n", map_port);
	else
		con_printf(CON_NET_DEALLOC, "\033[32mUPnP: \033[31mNO ROUTER ANSWER\033[32m, forward UDP %d by hand if others cannot link\033[0m\n", map_port);
}
#else
void upnp_open_port(int port) { (void)port; }
void upnp_poll(void) { }
#endif
