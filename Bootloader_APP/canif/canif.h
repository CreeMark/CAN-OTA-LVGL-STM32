#include "main.h"
#include "can.h"
#include "iso_tp_cfg.h"
#include "isotp.h"

#ifndef __CANIF_H__
#define __CANIF_H__

#define CAN_OTA_TIMEOUT_MS      (30000UL)
#define CAN_ID_OTA_RECV 				(0x0B1)            // OTA���� Ŀ���-�������� ����ID
#define CAN_ID_OTA_SEND 				(0x0B2)            // OTA���� ������-��Ŀ��� ����ID


#define CAN_ID_CALL_OTA 				(0x0B3)       		 // ����������־ ����ID
#define CAN_ID_UI 							(0x0B4)            // UI ˢ������ID

#define CAN_ID_CALL_OTA_ACK 		(0x0D3)  					 // ��������ȷ�� ����ID

extern uint8_t canif_is_timeout(void);
extern void canif_reset_timeout(void);
extern IsoTpLink g_link;
uint8_t canif_init(void);

void CAN1_Send_Test(void);
uint8_t CAN1_Send_Msg(uint32_t id, uint8_t *msg, uint8_t len);
uint8_t CAN1_Recv_Msg(uint32_t *id, uint8_t *buf);
void canif_poll_rx_debug(void);

#endif /* __CANIF_H__ */
