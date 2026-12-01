// Ferramenta de teste CCcam (v1.80.0): um reader falso e um cliente que gera ECMs, para ensaiar o MultiCS de ponta a ponta.
// Usa as funcoes de cifra do proprio MultiCS (src/msg-cccam.c), por isso o protocolo e' o mesmo por construcao.
//   cctool server PORTA USER PASS CAID LOG      reader falso; o comportamento depende do SID pedido:
//        0002 0005 0006 -> nunca responde | 0003 -> CW 12 s depois | 0004 -> recusa (NOK) 12 s depois | outros -> CW imediata
//   cctool client HOST PORTA USER PASS CAID "espera_ms:sid,espera_ms:sid,..."     envia os ECMs por ordem e mostra as respostas
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <unistd.h>
#include <errno.h>
#include <poll.h>
#include <time.h>
#include <sys/time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include "common.h"
#include "debug.h"
#include "sockets.h"
#include "sha1.h"
#include "msg-cccam.h"

// --- o que msg-cccam.c precisa do resto do MultiCS
void mlogf( int lineloglevel, uint32_t flag, char *format, ...) { (void)lineloglevel; (void)flag; (void)format; }
uint32_t getdbgflag( int i, int j, int k) { (void)i; (void)j; (void)k; return 0; }
int recv_nonb(int sock, uint8_t *buf, int len, int timeout)
{
	int got = 0;
	while (got<len) {
		struct pollfd p; p.fd = sock; p.events = POLLIN; p.revents = 0;
		int r = poll(&p, 1, timeout);
		if (r<=0) return got ? got : -2;
		r = recv(sock, buf+got, len-got, 0);
		if (r<=0) return got ? got : r;
		got += r;
	}
	return got;
}
int send_nonb(int sock, uint8_t *buf, int len, int to)
{
	int sent = 0; (void)to;
	while (sent<len) { int r = send(sock, buf+sent, len-sent, MSG_NOSIGNAL); if (r<=0) return 0; sent += r; }
	return 1;
}

static uint32_t t0;
static uint32_t now_ms(void) { struct timeval tv; gettimeofday(&tv, NULL); return (uint32_t)(tv.tv_sec*1000 + tv.tv_usec/1000); }
static FILE *logf_;
static void say(const char *fmt, ...)
{
	va_list ap; va_start(ap, fmt);
	fprintf(logf_, "%6u ", now_ms()-t0); vfprintf(logf_, fmt, ap); fprintf(logf_, "\n"); fflush(logf_);
	va_end(ap);
}
// CW que o reader falso da' para uma ECM (o cliente calcula a mesma para conferir)
static void cw_for(uint8_t *ecm, uint8_t *cw)
{
	int i;
	for (i=0; i<16; i++) cw[i] = ecm[4+i] ^ 0xA5;
	for (i=0; i<16; i+=4) cw[i+3] = (uint8_t)(cw[i]+cw[i+1]+cw[i+2]);
}

// ---------------------------------------------------------------- reader falso
static int run_server(int port, char *user, char *pass, int caid)
{
	int ls = socket(AF_INET, SOCK_STREAM, 0), one = 1, conn = -1, logins = 0;
	struct sockaddr_in sa; struct cc_crypt_block sendblock, recvblock;
	uint8_t nodeid[8] = {0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88}, clinode[8];
	uint8_t buf[CC_MAXMSGSIZE], data[64], hash[20];
	int late_kind = 0; uint32_t late_at = 0, late_card = 0; uint8_t late_cw[16]; int late_sid = 0;
	setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
	memset(&sa, 0, sizeof(sa)); sa.sin_family = AF_INET; sa.sin_port = htons(port); sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	if (bind(ls, (struct sockaddr*)&sa, sizeof(sa)) || listen(ls, 4)) { perror("bind"); return 1; }
	say("LISTEN %d", port);
	for (;;) {
		struct pollfd p[2]; int n = 1, i;
		p[0].fd = ls; p[0].events = POLLIN; p[0].revents = 0;
		if (conn>=0) { p[1].fd = conn; p[1].events = POLLIN; p[1].revents = 0; n = 2; }
		poll(p, n, 100);
		if (late_kind && conn>=0 && (int32_t)(now_ms()-late_at)>=0) {
			if (late_kind==1) {
				uint8_t tmp[16]; memcpy(tmp, late_cw, 16);
				cc_crypt_cw(clinode, late_card, tmp);
				cc_msg_send(conn, &sendblock, CC_MSG_ECM_REQUEST, 16, tmp);
				cc_encrypt(&sendblock, tmp, 16); // additional crypto step
				say("LATECW sid=%04x", late_sid);
			} else { cc_msg_send(conn, &sendblock, CC_MSG_ECM_NOK2, 0, NULL); say("LATENOK sid=%04x", late_sid); }
			late_kind = 0;
		}
		if (p[0].revents & POLLIN) {
			int s = accept(ls, NULL, NULL); SHA_CTX ctx; char pwd[64]; uint8_t usr[20];
			if (s<0) continue;
			if (conn>=0) { close(conn); conn = -1; say("DROP ligacao anterior"); }
			late_kind = 0;
			setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
			for (i=0; i<16; i++) data[i] = (uint8_t)rand();
			send_nonb(s, data, 16, 500);
			cc_crypt_xor(data);
			SHA1_Init(&ctx); SHA1_Update(&ctx, data, 16); SHA1_Final(hash, &ctx);
			cc_crypt_init(&sendblock, hash, 20); cc_decrypt(&sendblock, data, 16);
			cc_crypt_init(&recvblock, data, 16); cc_decrypt(&recvblock, hash, 20);
			if (recv_nonb(s, buf, 20, 5000)!=20) { close(s); say("HANDSHAKE falhou (hash)"); continue; }
			cc_decrypt(&recvblock, buf, 20);
			if (memcmp(buf, hash, 20)) { close(s); say("HANDSHAKE hash errado"); continue; }
			if (recv_nonb(s, usr, 20, 5000)!=20) { close(s); continue; }
			cc_decrypt(&recvblock, usr, 20);
			memset(pwd, 0, sizeof(pwd)); strcpy(pwd, pass);
			cc_encrypt(&recvblock, (uint8_t*)pwd, strlen(pwd));
			if (recv_nonb(s, buf, 6, 5000)!=6) { close(s); continue; }
			cc_decrypt(&recvblock, buf, 6);
			if (memcmp(buf, "CCcam\0", 6) || strncmp((char*)usr, user, 20)) { close(s); say("LOGIN recusado"); continue; }
			memset(buf, 0, 20); memcpy(buf, "CCcam\0", 6);
			cc_encrypt(&sendblock, buf, 20); send_nonb(s, buf, 20, 100);
			conn = s; logins++;
			say("LOGIN %d", logins);
			continue;
		}
		if (conn>=0 && n==2 && (p[1].revents & (POLLIN|POLLHUP|POLLERR))) {
			int len = cc_msg_recv(conn, &recvblock, buf, 3000);
			if (len<4) { close(conn); conn = -1; late_kind = 0; say("DISCONNECT"); continue; }
			switch (buf[1]) {
				case CC_MSG_CLI_INFO:
					memcpy(clinode, buf+24, 8);
					memset(data, 0, sizeof(data)); // nao usado
					{ uint8_t inf[0x48]; memset(inf, 0, sizeof(inf)); memcpy(inf, nodeid, 8); strcpy((char*)inf+8, "2.3.0"); strcpy((char*)inf+40, "3367");
					  cc_msg_send(conn, &sendblock, CC_MSG_SRV_INFO, 0x48, inf); }
					break;
				case CC_MSG_CARD_REQ:
					{ uint8_t c[64]; memset(c, 0, sizeof(c)); c[3] = 0x64; c[7] = 0x64; c[8] = caid>>8; c[9] = caid&0xff; c[10] = 1; c[11] = 1;
					  c[20] = 1; c[28] = 1; memcpy(c+29, nodeid, 8);
					  cc_msg_send(conn, &sendblock, CC_MSG_CARD_ADD, 37, c); say("CARD enviado"); }
					break;
				case CC_MSG_KEEPALIVE:
					cc_msg_send(conn, &sendblock, CC_MSG_KEEPALIVE, 0, NULL);
					break;
				case CC_MSG_ECM_REQUEST: {
					uint32_t card = (buf[10]<<24)|(buf[11]<<16)|(buf[12]<<8)|buf[13];
					int sid = (buf[14]<<8)|buf[15];
					uint8_t cw[16]; cw_for(buf+17, cw);
					if (sid==2 || sid==5 || sid==6) say("ECM sid=%04x -> silencio", sid);
					else if (sid==3 || sid==4) {
						late_kind = (sid==3) ? 1 : 2; late_at = now_ms()+12000; late_card = card; late_sid = sid; memcpy(late_cw, cw, 16);
						say("ECM sid=%04x -> resposta daqui a 12 s", sid);
					}
					else {
						uint8_t tmp[16]; memcpy(tmp, cw, 16);
						cc_crypt_cw(clinode, card, tmp);
						cc_msg_send(conn, &sendblock, CC_MSG_ECM_REQUEST, 16, tmp);
						cc_encrypt(&sendblock, tmp, 16); // additional crypto step
						say("ECM sid=%04x -> CW", sid);
					}
					break; }
				default: break;
			}
		}
	}
	return 0;
}

// ---------------------------------------------------------------- cliente
static int run_client(char *host, int port, char *user, char *pass, int caid, char *script)
{
	int s = socket(AF_INET, SOCK_STREAM, 0), i, n = 0, one = 1;
	struct sockaddr_in sa; struct cc_crypt_block sendblock, recvblock; SHA_CTX ctx;
	uint8_t data[20], hash[20], buf[CC_MAXMSGSIZE], nodeid[8]; char pwd[64];
	uint32_t card = 0; int havecard = 0; char *tok;
	memset(&sa, 0, sizeof(sa)); sa.sin_family = AF_INET; sa.sin_port = htons(port); sa.sin_addr.s_addr = inet_addr(host);
	if (connect(s, (struct sockaddr*)&sa, sizeof(sa))) { perror("connect"); return 1; }
	setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
	for (i=0; i<8; i++) nodeid[i] = (uint8_t)rand();
	if (recv_nonb(s, data, 16, 5000)!=16) { say("CLIENT sem seed"); return 1; }
	cc_crypt_xor(data);
	SHA1_Init(&ctx); SHA1_Update(&ctx, data, 16); SHA1_Final(hash, &ctx);
	cc_crypt_init(&recvblock, hash, 20); cc_decrypt(&recvblock, data, 16);
	cc_crypt_init(&sendblock, data, 16); cc_decrypt(&sendblock, hash, 20);
	cc_msg_send(s, &sendblock, CC_MSG_NO_HEADER, 20, hash);
	memset(buf, 0, sizeof(buf)); strncpy((char*)buf, user, 20);
	cc_msg_send(s, &sendblock, CC_MSG_NO_HEADER, 20, buf);
	memset(buf, 0, sizeof(buf)); memset(pwd, 0, sizeof(pwd)); memcpy(buf, "CCcam\0", 6); strncpy(pwd, pass, 63);
	cc_encrypt(&sendblock, (uint8_t*)pwd, strlen(pwd));
	cc_msg_send(s, &sendblock, CC_MSG_NO_HEADER, 6, buf);
	if (recv_nonb(s, data, 20, 5000)!=20) { say("CLIENT login falhou"); return 1; }
	cc_decrypt(&recvblock, data, 20);
	if (memcmp(data, "CCcam", 5)) { say("CLIENT login recusado"); return 1; }
	memset(buf, 0, sizeof(buf)); strncpy((char*)buf, user, 20); memcpy(buf+20, nodeid, 8); strcpy((char*)buf+29, "2.3.0"); strcpy((char*)buf+61, "3367");
	cc_msg_send(s, &sendblock, CC_MSG_CLI_INFO, 93, buf);
	cc_msg_send(s, &sendblock, CC_MSG_CARD_REQ, 0, NULL);
	{ uint32_t until = now_ms()+4000;
	  while (!havecard && (int32_t)(now_ms()-until)<0) {
		struct pollfd p; p.fd = s; p.events = POLLIN; p.revents = 0;
		if (poll(&p, 1, 200)<=0) continue;
		i = cc_msg_recv(s, &recvblock, buf, 3000); if (i<4) { say("CLIENT ligacao caiu"); return 1; }
		if (buf[1]==CC_MSG_CARD_ADD && ((buf[12]<<8)|buf[13])==caid) { card = (buf[4]<<24)|(buf[5]<<16)|(buf[6]<<8)|buf[7]; havecard = 1; }
	  } }
	say("CLIENT ligado, card %s (%x)", havecard?"ok":"em falta", card);
	for (tok = strtok(script, ","); tok; tok = strtok(NULL, ",")) {
		int wait = atoi(tok), sid = (int)strtol(strchr(tok, ':')+1, NULL, 16), done = 0;
		uint8_t ecm[48], want[16]; uint32_t sent, until;
		n++;
		usleep(wait*1000);
		ecm[0] = 0x80 | (n&1); ecm[1] = 0x70; ecm[2] = 45;
		for (i=3; i<48; i++) ecm[i] = (uint8_t)rand();
		cw_for(ecm, want);
		buf[0] = caid>>8; buf[1] = caid&0xff; buf[2] = buf[3] = buf[4] = buf[5] = 0;
		buf[6] = card>>24; buf[7] = card>>16; buf[8] = card>>8; buf[9] = card&0xff;
		buf[10] = sid>>8; buf[11] = sid&0xff; buf[12] = 48; memcpy(buf+13, ecm, 48);
		cc_msg_send(s, &sendblock, CC_MSG_ECM_REQUEST, 13+48, buf);
		sent = now_ms(); until = sent+15000;
		while (!done && (int32_t)(now_ms()-until)<0) {
			struct pollfd p; p.fd = s; p.events = POLLIN; p.revents = 0;
			if (poll(&p, 1, 200)<=0) continue;
			i = cc_msg_recv(s, &recvblock, buf, 3000);
			if (i<4) { say("RESULT %d sid=%04x LIGACAO-CAIU", n, sid); return 1; }
			if (buf[1]==CC_MSG_ECM_REQUEST) {
				uint8_t cw[16];
				cc_crypt_cw(nodeid, card, buf+4); memcpy(cw, buf+4, 16);
				cc_decrypt(&recvblock, buf+4, i-4); // additional crypto step
				say("RESULT %d sid=%04x %s %ums", n, sid, memcmp(cw, want, 16) ? "CW-ERRADA" : "CW-CERTA", now_ms()-sent); done = 1;
			}
			else if (buf[1]==CC_MSG_ECM_NOK1 || buf[1]==CC_MSG_ECM_NOK2) { say("RESULT %d sid=%04x NOK %ums", n, sid, now_ms()-sent); done = 1; }
			else if (buf[1]==CC_MSG_KEEPALIVE) cc_msg_send(s, &sendblock, CC_MSG_KEEPALIVE, 0, NULL);
		}
		if (!done) say("RESULT %d sid=%04x SEM-RESPOSTA", n, sid);
	}
	close(s);
	return 0;
}

int main(int argc, char **argv)
{
	t0 = now_ms(); srand(time(NULL) ^ getpid()); logf_ = stdout;
	if (argc>=7 && !strcmp(argv[1], "server")) { logf_ = fopen(argv[6], "a"); if (!logf_) return 1; return run_server(atoi(argv[2]), argv[3], argv[4], (int)strtol(argv[5], NULL, 16)); }
	if (argc>=8 && !strcmp(argv[1], "client")) return run_client(argv[2], atoi(argv[3]), argv[4], argv[5], (int)strtol(argv[6], NULL, 16), argv[7]);
	fprintf(stderr, "uso: cctool server PORTA USER PASS CAID LOG | cctool client HOST PORTA USER PASS CAID \"ms:sid,...\"\n");
	return 2;
}
