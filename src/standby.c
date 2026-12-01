///////////////////////////////////////////////////////////////////////////////
// v1.80.0 SERVER STANDBY - ver standby.h
// Os tempos sao GetTickCount() (ms, 32 bits): as comparacoes usam a diferenca
// com sinal para atravessarem a volta do relogio (49 dias).
///////////////////////////////////////////////////////////////////////////////

int standby_sleeping(struct srv_standby_data *sb, uint32_t now)
{
	if (!sb->sleeping) return 0;
	if ( (int32_t)(now - sb->until) >= 0 ) { // passou o tempo: acorda
		sb->sleeping = 0;
		sb->late_pending = 0;
		return 0;
	}
	return 1;
}

int standby_enter(struct srv_standby_data *sb, uint32_t now, uint32_t sleep_ms, int maxfails)
{
	sb->total++;
	if (!sleep_ms) { standby_reset(sb); return 0; } // SERVER STANDBY: 0 -> comportamento classico
	if (sb->fails<255) sb->fails++;
	if ( (maxfails>0) && (sb->fails>=maxfails) ) { standby_reset(sb); return 0; } // ligacao morta: religar
	sb->sleeping = 1;
	sb->until = now + sleep_ms;
	return 1;
}

void standby_reply(struct srv_standby_data *sb)
{
	sb->fails = 0;
	sb->sleeping = 0;
	sb->late_pending = 0;
}

void standby_setlate(struct srv_standby_data *sb, uint32_t cardid)
{
	sb->late_pending = 1;
	sb->late_cardid = cardid;
}

int standby_late(struct srv_standby_data *sb, uint32_t *cardid)
{
	if (!sb->late_pending) return 0;
	if (cardid) *cardid = sb->late_cardid;
	standby_reply(sb);
	return 1;
}

void standby_reset(struct srv_standby_data *sb)
{
	sb->fails = 0;
	sb->sleeping = 0;
	sb->late_pending = 0;
}

static struct noans_data *noans_find(struct srv_standby_data *sb, uint16_t caid, uint32_t prov, uint16_t sid)
{
	int i;
	for (i=0; i<NOANS_CACHE_MAX; i++) {
		struct noans_data *e = &sb->noans[i];
		if ( e->used && (e->sid==sid) && (e->caid==caid) && (e->prov==prov) ) return e;
	}
	return NULL;
}

void noans_mark(struct srv_standby_data *sb, uint16_t caid, uint32_t prov, uint16_t sid, uint32_t now, uint32_t base_ms)
{
	int i;
	uint32_t pause;
	struct noans_data *e;
	if (!base_ms) return;
	e = noans_find(sb, caid, prov, sid);
	if (e) {
		// falha muito depois de a pausa anterior acabar: conta como a primeira
		if ( (int32_t)(now - e->until) > (int32_t)NOANS_MAX_MS ) e->fails = 0;
	}
	else {
		// entrada livre; senao a que acaba mais cedo (a mais antiga)
		struct noans_data *old = &sb->noans[0];
		for (i=0; i<NOANS_CACHE_MAX; i++) {
			struct noans_data *c = &sb->noans[i];
			if (!c->used) { old = c; break; }
			if ( (int32_t)(c->until - old->until) < 0 ) old = c;
		}
		e = old;
		e->used = 1; e->caid = caid; e->prov = prov; e->sid = sid; e->fails = 0;
	}
	if (e->fails<16) e->fails++;
	pause = base_ms;
	for (i=1; i<e->fails; i++) {
		if (pause >= NOANS_MAX_MS/2) { pause = NOANS_MAX_MS; break; }
		pause *= 2;
	}
	if (pause > NOANS_MAX_MS) pause = NOANS_MAX_MS;
	e->until = now + pause;
}

int noans_check(struct srv_standby_data *sb, uint16_t caid, uint32_t prov, uint16_t sid, uint32_t now)
{
	struct noans_data *e = noans_find(sb, caid, prov, sid);
	if (!e) return 0;
	return ( (int32_t)(now - e->until) < 0 );
}

void noans_clear(struct srv_standby_data *sb, uint16_t caid, uint32_t prov, uint16_t sid)
{
	struct noans_data *e = noans_find(sb, caid, prov, sid);
	if (e) e->used = 0;
}

int noans_count(struct srv_standby_data *sb, uint32_t now)
{
	int i, n = 0;
	for (i=0; i<NOANS_CACHE_MAX; i++)
		if ( sb->noans[i].used && ((int32_t)(now - sb->noans[i].until) < 0) ) n++;
	return n;
}
