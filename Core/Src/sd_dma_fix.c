/**
 * @file  sd_dma_fix.c
 * @brief Strong overrides of the weak SD DMA block functions in
 *        FATFS/Target/bsp_driver_sd.c.
 *
 * CubeMX puts SDMMC1_RX on DMA2 channel 4 and SDMMC1_TX on DMA2 channel 5,
 * and selects request 7 (SDMMC1) for both in DMA2_CSELR. With both channels
 * selecting SDMMC1, channel 4 never services the request: every DMA read
 * overruns the SDMMC FIFO (HAL_SD_ERROR_RX_OVERRUN) and f_mount fails with
 * FR_DISK_ERR. Polling reads are unaffected.
 *
 * Before each transfer, select SDMMC1 only on the channel that
 * transfer uses. This file is **not** generated!
 */
#include "main.h"
#include "bsp_driver_sd.h"

extern SD_HandleTypeDef hsd1;

#define SDMMC1_DMA_REQUEST 7U

static void select_sdmmc1_channel(
	uint32_t use_mask,
	uint32_t use_pos,
    uint32_t other_mask
){
  MODIFY_REG(DMA2_CSELR->CSELR, use_mask | other_mask,
             SDMMC1_DMA_REQUEST << use_pos);
}

uint8_t BSP_SD_ReadBlocks_DMA(uint32_t* pData, uint32_t ReadAddr, uint32_t NumOfBlocks) {
  select_sdmmc1_channel(DMA_CSELR_C4S_Msk, DMA_CSELR_C4S_Pos, DMA_CSELR_C5S_Msk);

  if (HAL_SD_ReadBlocks_DMA(&hsd1, (uint8_t*)pData, ReadAddr, NumOfBlocks) != HAL_OK) {
    return MSD_ERROR;
  }

  return MSD_OK;
}

uint8_t BSP_SD_WriteBlocks_DMA(uint32_t* pData, uint32_t WriteAddr, uint32_t NumOfBlocks) {
  select_sdmmc1_channel(DMA_CSELR_C5S_Msk, DMA_CSELR_C5S_Pos, DMA_CSELR_C4S_Msk);

  if (HAL_SD_WriteBlocks_DMA(&hsd1, (uint8_t*)pData, WriteAddr, NumOfBlocks) != HAL_OK) {
    return MSD_ERROR;
  }

  return MSD_OK;
}
