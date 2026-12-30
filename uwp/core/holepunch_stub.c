// PSN internet remote play is not part of the Xbox build (LAN only).
// The upstream session/ctrl code still references these symbols.
#ifndef _WIN32
#include <arpa/inet.h>
#endif
#include <chiaki/remote/holepunch.h>
#include <string.h>

// These are only reached when a holepunch session exists, and the Xbox app never creates one.
ChiakiHolepunchRegistInfo chiaki_get_regist_info(ChiakiHolepunchSession s) { (void)s; ChiakiHolepunchRegistInfo i; memset(&i, 0, sizeof(i)); return i; }
void chiaki_get_ps_selected_addr(ChiakiHolepunchSession s, char *ip) { (void)s; if(ip) ip[0] = '\0'; }
uint16_t chiaki_get_ps_ctrl_port(ChiakiHolepunchSession s) { (void)s; return 0; }
chiaki_socket_t *chiaki_get_holepunch_sock(ChiakiHolepunchSession s, ChiakiHolepunchPortType t) { (void)s; (void)t; return NULL; }
ChiakiErrorCode holepunch_session_create_offer(ChiakiHolepunchSession s) { (void)s; return CHIAKI_ERR_UNINITIALIZED; }
ChiakiErrorCode chiaki_holepunch_session_punch_hole(ChiakiHolepunchSession s, ChiakiHolepunchPortType t) { (void)s; (void)t; return CHIAKI_ERR_UNINITIALIZED; }
void chiaki_holepunch_session_fini(ChiakiHolepunchSession s) { (void)s; }
