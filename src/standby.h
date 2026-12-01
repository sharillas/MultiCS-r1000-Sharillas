///////////////////////////////////////////////////////////////////////////////
// v1.80.0 SERVER STANDBY
// Um reader que fica sem responder a um ECM deixa de ser desligado: fica em
// standby (ligacao aberta) durante uns segundos e o canal que ficou sem
// resposta fica em pausa NESSE reader, com retoma mais tarde ("voltar a pedir
// para ver se ja tem o canal"). Modulo sem dependencias, para poder ser testado
// sozinho (tests/test_standby.c).
///////////////////////////////////////////////////////////////////////////////
#ifndef _STANDBY_H_
#define _STANDBY_H_

#include <stdint.h>

#define NOANS_CACHE_MAX 32
#define NOANS_MAX_MS    3600000u   // a pausa por canal nunca passa de 60 min

struct noans_data {
	uint32_t until;   // ticks: fim da pausa
	uint32_t prov;
	uint16_t caid;
	uint16_t sid;
	uint8_t  fails;   // falhas seguidas neste canal (a pausa dobra a cada uma)
	uint8_t  used;
};

struct srv_standby_data {
	uint32_t until;        // ticks: fim do standby (valido se sleeping)
	uint32_t late_cardid;  // CCcam: card do pedido que expirou
	uint32_t total;        // vezes que o reader entrou em standby
	uint8_t  sleeping;
	uint8_t  fails;        // timeouts seguidos sem qualquer resposta pelo meio
	uint8_t  late_pending; // CCcam: a resposta ao pedido que expirou ainda pode chegar
	struct noans_data noans[NOANS_CACHE_MAX];
};

// 1 = o reader esta em standby (acorda sozinho quando o tempo passa)
int  standby_sleeping(struct srv_standby_data *sb, uint32_t now);
// timeout de ECM. 1 = fica ligado, em standby; 0 = desligar (standby desligado, ou maxfails timeouts seguidos)
int  standby_enter(struct srv_standby_data *sb, uint32_t now, uint32_t sleep_ms, int maxfails);
// chegou uma resposta a um pedido: acorda e zera as falhas seguidas
void standby_reply(struct srv_standby_data *sb);
// CCcam: guardar o card do pedido que expirou (a resposta nao traz identificacao)
void standby_setlate(struct srv_standby_data *sb, uint32_t cardid);
// chegou uma resposta sem pedido pendente. 1 = e' a do pedido que expirou (devolve o card) e acorda o reader
int  standby_late(struct srv_standby_data *sb, uint32_t *cardid);
// a ligacao caiu: esquece o standby (a pausa por canal mantem-se)
void standby_reset(struct srv_standby_data *sb);

// o canal ficou sem resposta neste reader: pausa base_ms, a dobrar em cada falha seguida (0 = sem pausa)
void noans_mark(struct srv_standby_data *sb, uint16_t caid, uint32_t prov, uint16_t sid, uint32_t now, uint32_t base_ms);
// 1 = este canal esta em pausa neste reader
int  noans_check(struct srv_standby_data *sb, uint16_t caid, uint32_t prov, uint16_t sid, uint32_t now);
// o reader respondeu com CW a este canal: limpa o historico
void noans_clear(struct srv_standby_data *sb, uint16_t caid, uint32_t prov, uint16_t sid);
// canais em pausa neste momento (para a GUI)
int  noans_count(struct srv_standby_data *sb, uint32_t now);

#endif
