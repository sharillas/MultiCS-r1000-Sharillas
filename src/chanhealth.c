///////////////////////////////////////////////////////////////////////////////
// chanhealth.c - v1.70.27
// Saude por canal (caid:sid): observabilidade + auto-deteccao de porta envenenada.
//
// Problema (ver notas/ESTUDO 17): quando um SID vem em 2 CA systems (ex. 1802 NOS
// e 1814 MEO), uma das portas e' respondida por geradores (CW falsa checksum-valida).
// A box pede os dois, mistura as CW no descrambler -> freeze. A porta ma' denuncia-se
// porque a box RE-PEDE o mesmo ECM (nao descodificou) = sinal do dcw_badmark.
//
// Dois sinais, sem precisar de mexer na box:
//  - cwcount  : CWs entregues (latencia percebida pelo cliente registada em setdcw)
//  - nokcount : re-pedidos (feedback do cliente, via dcw_badmark)
// Deteccao: caid:sid com NOK% alto E um irmao (mesmo SID, outro CAID) saudavel.
//
// g_caidguard: 0=OFF (so GUI), 1=LOG (reporta no log), 2=ENFORCE (NOK na porta ma').
// Default 0. Tabela fixa com hash+sondagem, sem locks (contadores aproximados, nunca
// crasha: array fixo, indices limitados, sem ponteiros a desreferenciar).
///////////////////////////////////////////////////////////////////////////////

struct chanhealth_data g_chanhealth[CHANHEALTH_MAX];
uint8_t g_caidguard = 0;

static struct chanhealth_data *chanhealth_slot(uint16_t caid, uint16_t sid, int create)
{
	uint32_t key = ((uint32_t)caid<<16) | sid;
	uint32_t h = (key * 2654435761u) % CHANHEALTH_MAX;
	uint32_t now = GetTickCount();
	int i;
	for (i=0; i<8; i++) {
		uint32_t idx = (h+i) % CHANHEALTH_MAX;
		struct chanhealth_data *e = &g_chanhealth[idx];
		if (e->caid==caid && e->sid==sid) return e;
		if (e->caid==0 && e->sid==0) {
			if (!create) return NULL;
			memset(e, 0, sizeof(*e));
			e->caid = caid; e->sid = sid; e->lastseen = now;
			return e;
		}
		// slot ocupado por outro canal ha' mais de 30 min: reclamar
		if (create && (uint32_t)(now - e->lastseen) > 1800000) {
			memset(e, 0, sizeof(*e));
			e->caid = caid; e->sid = sid; e->lastseen = now;
			return e;
		}
	}
	// regiao cheia: reutiliza o slot base (stats aproximados)
	if (create) {
		struct chanhealth_data *e = &g_chanhealth[h];
		memset(e, 0, sizeof(*e));
		e->caid = caid; e->sid = sid; e->lastseen = now;
		return e;
	}
	return NULL;
}

void chanhealth_record_cw(uint16_t caid, uint16_t sid, uint32_t lat_ms)
{
	if (!caid) return;
	if (lat_ms > 60000) lat_ms = 60000; // cap p/ nao enviesar a media com recvtime invalido
	struct chanhealth_data *e = chanhealth_slot(caid, sid, 1);
	if (!e) return;
	if (e->cwcount >= 4000) { e->cwcount/=2; e->nokcount/=2; e->lat_sum/=2; } // decay rolling (recencia)
	e->cwcount++;
	e->lat_sum += lat_ms;
	if (lat_ms > e->lat_max) e->lat_max = lat_ms;
	e->lastseen = GetTickCount();
}

void chanhealth_record_nok(uint16_t caid, uint16_t sid)
{
	if (!caid) return;
	struct chanhealth_data *e = chanhealth_slot(caid, sid, 1);
	if (!e) return;
	e->nokcount++;
	e->lastseen = GetTickCount();
}

// 1 = suspeito de envenenamento: volume minimo + NOK% alto + irmao (mesmo SID, outro
// CAID) saudavel. O irmao saudavel e' a salvaguarda: um canal que e' mesmo so' de uma
// porta (sem irmao) NUNCA e' penalizado.
int chanhealth_is_poisoned(uint16_t caid, uint16_t sid)
{
	struct chanhealth_data *e = chanhealth_slot(caid, sid, 0);
	if (!e || e->cwcount < 20) return 0;
	if (e->nokcount * 100 < e->cwcount * 50) return 0; // < 50% NOK -> nao suspeito
	int i;
	for (i=0; i<CHANHEALTH_MAX; i++) {
		struct chanhealth_data *s = &g_chanhealth[i];
		if (s->caid && s->sid==sid && s->caid!=caid && s->cwcount>=20) {
			if (s->nokcount * 100 < s->cwcount * 20) return 1; // irmao com < 20% NOK = saudavel
		}
	}
	return 0;
}

// Chamado no caminho do ECM (filter_ecm_check). OFF -> custo zero. Loga (rate-limit 5min
// por canal) em LOG/ENFORCE; devolve 1 (bloquear) so' em ENFORCE.
int caidguard_blocks(uint16_t caid, uint16_t sid)
{
	if (!g_caidguard) return 0;
	if (!chanhealth_is_poisoned(caid, sid)) return 0;
	struct chanhealth_data *e = chanhealth_slot(caid, sid, 0);
	uint32_t now = GetTickCount();
	if (e && (uint32_t)(now - e->lastlog) > 300000) {
		e->lastlog = now;
		mlogf(LOGINFO, 0, " CAIDGUARD: canal %04x:%04x suspeito de envenenamento (NOK alto + irmao saudavel)%s\n",
			caid, sid, (g_caidguard==2) ? " -> NOK (enforce)" : " (log)");
	}
	return (g_caidguard==2) ? 1 : 0;
}
