// Testes do modulo SERVER STANDBY (v1.80.0). Compilar e correr:
//   gcc -std=gnu90 -fpack-struct -Isrc tests/test_standby.c -o /tmp/test_standby && /tmp/test_standby
#include <stdio.h>
#include <string.h>
#include "standby.h"
#include "standby.c"

static int fails = 0, total = 0;
#define CHECK(name, cond) do { total++; if (cond) printf("ok    %s\n", name); else { printf("FALHA %s (linha %d)\n", name, __LINE__); fails++; } } while(0)

#define S   1000u
#define MIN 60000u

int main(void)
{
	struct srv_standby_data sb;
	uint32_t card = 0;

	// --- standby do reader inteiro
	memset(&sb, 0, sizeof(sb));
	CHECK("acordado de inicio", !standby_sleeping(&sb, 5000));
	CHECK("timeout com standby 30s: fica ligado", standby_enter(&sb, 10*S, 30*S, 5)==1);
	CHECK("dorme logo a seguir", standby_sleeping(&sb, 10*S+1));
	CHECK("ainda dorme aos 29,9s", standby_sleeping(&sb, 10*S+29900));
	CHECK("acorda sozinho aos 30s", !standby_sleeping(&sb, 40*S));
	CHECK("conta as entradas em standby", sb.total==1);

	memset(&sb, 0, sizeof(sb));
	CHECK("standby 0 = classico: mandar desligar", standby_enter(&sb, 10*S, 0, 5)==0);
	CHECK("classico nao fica a dormir", !standby_sleeping(&sb, 10*S+1));

	// --- rede de seguranca: N timeouts seguidos sem resposta
	memset(&sb, 0, sizeof(sb));
	CHECK("1a falha fica", standby_enter(&sb, 1*MIN, 30*S, 3)==1);
	CHECK("2a falha fica", standby_enter(&sb, 2*MIN, 30*S, 3)==1);
	CHECK("3a falha seguida manda desligar", standby_enter(&sb, 3*MIN, 30*S, 3)==0);
	CHECK("depois de desligar recomeca a contar", standby_enter(&sb, 4*MIN, 30*S, 3)==1);

	memset(&sb, 0, sizeof(sb));
	standby_enter(&sb, 1*MIN, 30*S, 3); standby_enter(&sb, 2*MIN, 30*S, 3);
	standby_reply(&sb);
	CHECK("uma resposta acorda o reader", !standby_sleeping(&sb, 2*MIN+1));
	CHECK("uma resposta zera as falhas seguidas", standby_enter(&sb, 3*MIN, 30*S, 3)==1 && standby_enter(&sb, 4*MIN, 30*S, 3)==1);

	memset(&sb, 0, sizeof(sb));
	CHECK("maxfails 0 = nunca desliga", standby_enter(&sb, 1, 30*S, 0)==1 && standby_enter(&sb, 2, 30*S, 0)==1 && standby_enter(&sb, 3, 30*S, 0)==1 && standby_enter(&sb, 4, 30*S, 0)==1 && standby_enter(&sb, 5, 30*S, 0)==1 && standby_enter(&sb, 6, 30*S, 0)==1);

	// --- CCcam: resposta atrasada ao pedido que expirou
	memset(&sb, 0, sizeof(sb));
	CHECK("sem pedido expirado nao ha resposta atrasada", standby_late(&sb, &card)==0);
	standby_enter(&sb, 10*S, 30*S, 5); standby_setlate(&sb, 0x1234abcd);
	CHECK("resposta durante o standby e' a atrasada", standby_late(&sb, &card)==1 && card==0x1234abcd);
	CHECK("a resposta atrasada acorda o reader", !standby_sleeping(&sb, 11*S));
	CHECK("so' uma resposta atrasada por pedido", standby_late(&sb, &card)==0);
	standby_enter(&sb, 60*S, 30*S, 5); standby_setlate(&sb, 7);
	standby_sleeping(&sb, 91*S);
	CHECK("fim do standby esquece a resposta atrasada", standby_late(&sb, &card)==0);

	// --- pausa por canal
	memset(&sb, 0, sizeof(sb));
	CHECK("canal livre de inicio", !noans_check(&sb, 0x1802, 0, 0x06a8, 1000));
	noans_mark(&sb, 0x1802, 0, 0x06a8, 100*S, 10*MIN);
	CHECK("canal em pausa depois de ficar sem resposta", noans_check(&sb, 0x1802, 0, 0x06a8, 100*S+1));
	CHECK("outro canal do mesmo reader continua livre", !noans_check(&sb, 0x1802, 0, 0x0708, 100*S+1));
	CHECK("mesmo sid noutro caid continua livre", !noans_check(&sb, 0x1814, 0, 0x06a8, 100*S+1));
	CHECK("mesmo sid noutro provider continua livre", !noans_check(&sb, 0x1802, 0x4901, 0x06a8, 100*S+1));
	CHECK("pausa de 10 min: ainda aos 9m59", noans_check(&sb, 0x1802, 0, 0x06a8, 100*S+10*MIN-1000));
	CHECK("volta a pedir aos 10 min", !noans_check(&sb, 0x1802, 0, 0x06a8, 100*S+10*MIN));
	noans_mark(&sb, 0x1802, 0, 0x06a8, 100*S+10*MIN+5*S, 10*MIN);
	CHECK("2a falha: pausa dobra (20 min)", noans_check(&sb, 0x1802, 0, 0x06a8, 100*S+10*MIN+5*S+19*MIN) && !noans_check(&sb, 0x1802, 0, 0x06a8, 100*S+10*MIN+5*S+20*MIN));
	{
		uint32_t t = 100*S+31*MIN; int i;
		for (i=0; i<10; i++) { noans_mark(&sb, 0x1802, 0, 0x06a8, t, 10*MIN); t += 61*MIN; }
		t -= 61*MIN;
		CHECK("a pausa nunca passa de 60 min", noans_check(&sb, 0x1802, 0, 0x06a8, t+59*MIN) && !noans_check(&sb, 0x1802, 0, 0x06a8, t+60*MIN));
	}
	noans_clear(&sb, 0x1802, 0, 0x06a8);
	noans_mark(&sb, 0x1802, 0, 0x06a8, 5000*S, 10*MIN);
	CHECK("uma CW boa limpa o historico (volta a 10 min)", noans_check(&sb, 0x1802, 0, 0x06a8, 5000*S+9*MIN) && !noans_check(&sb, 0x1802, 0, 0x06a8, 5000*S+10*MIN));

	memset(&sb, 0, sizeof(sb));
	noans_mark(&sb, 0x1802, 0, 0x06a8, 100*S, 10*MIN);
	noans_mark(&sb, 0x1802, 0, 0x06a8, 100*S+10*MIN+3*60*MIN, 10*MIN);
	CHECK("falha muito depois da anterior conta como primeira", !noans_check(&sb, 0x1802, 0, 0x06a8, 100*S+10*MIN+3*60*MIN+10*MIN));

	memset(&sb, 0, sizeof(sb));
	noans_mark(&sb, 0x1802, 0, 0x06a8, 100*S, 0);
	CHECK("retry 0 = sem pausa por canal", !noans_check(&sb, 0x1802, 0, 0x06a8, 100*S+1));

	memset(&sb, 0, sizeof(sb));
	{
		int i, blocked = 0;
		for (i=0; i<NOANS_CACHE_MAX+8; i++) noans_mark(&sb, 0x1802, 0, (uint16_t)(0x100+i), 100*S+i, 10*MIN);
		for (i=0; i<NOANS_CACHE_MAX+8; i++) blocked += noans_check(&sb, 0x1802, 0, (uint16_t)(0x100+i), 200*S);
		CHECK("tabela cheia: guarda os mais recentes sem rebentar", blocked==NOANS_CACHE_MAX && noans_check(&sb, 0x1802, 0, (uint16_t)(0x100+NOANS_CACHE_MAX+7), 200*S) && !noans_check(&sb, 0x1802, 0, 0x100, 200*S));
	}

	// --- relogio de 32 bits a dar a volta (49 dias)
	memset(&sb, 0, sizeof(sb));
	standby_enter(&sb, 0xFFFFFF00u, 30*S, 5);
	CHECK("standby atravessa a volta do relogio", standby_sleeping(&sb, 0x00000100u) && !standby_sleeping(&sb, 0xFFFFFF00u + 30*S));
	noans_mark(&sb, 0x1802, 0, 0x0001, 0xFFFFFF00u, 10*MIN);
	CHECK("pausa por canal atravessa a volta do relogio", noans_check(&sb, 0x1802, 0, 0x0001, 0x00001000u) && !noans_check(&sb, 0x1802, 0, 0x0001, 0xFFFFFF00u + 10*MIN));

	printf("\n%d/%d\n", total-fails, total);
	return fails ? 1 : 0;
}
