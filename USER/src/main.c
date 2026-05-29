#include "..\inc\main.h"
#include "system_cw32l010.h"
#include "cw32l010_gpio.h"
#include "cw32l010_flash.h"
#include "cw32l010_systick.h"
#include "cw32l010_sysctrl.h"
#include "interrupts_cw32l010.h"
#include "cw32l010_uart.h"
#include "common.h"
#include <string.h>

/* 串口波特率 */
#define BAUD_RATE        115200
/* 外设时钟频率 */
#define PCLK_FREQ        48000000

/***函数指针的使用（但是强制转换类型在编译的时候，使用的时候发现类型不匹配，会进行报错）
void my_function(void) {
    // 函数体
}

// 以下三种方式等价：
my_function();           // 直接调用
(&my_function)();        // 取地址后调用
void (*ptr)(void) = my_function;  // 赋值给函数指针
ptr();                   // 通过指针调用
***/

/* 声明定义在其他文件中的外部变量 */
extern func_ptr_t Jump_To_Application;
extern uint32_t JumpAddress;
uint8_t	receive_app_done = 0;	

/* 定义一个Flash页具有多少个字节 */
#define FLASH_PAGE_SIZE 				512	


#define FLASH_APP_BASE_ADDR 		0x0001000				//BOOTLOAD 预留16K空间，APP程序从0x08004000开始 
#define FLASH_START_ADDR            0x0001000
#define app_update_flag_addr 		0x0000E08	//地址要超出APP的内容范围。demo的bin内容在0x080054F8截止
#define ir_ota_addr                 0x0000E00
#define FLASH_MEMORY_BASE           0x00000000UL 		/*!< FLASH(up to 64 KB) base address in the alias region  */
#define SRAM_MEMORY_BASE            0x20000000UL 		/*!< SRAM1(8 KB) base address in the alias region         */
#define VECT_TAB_OFFSET             0x00001000UL

/* 函数向前声明，告知编译器函数存在 */
void RCC_Configuration(void);
void GPIO_Configuration(void);
void UART1_Configuration(void);


uint8_t TxRxBuffer[6];
uint8_t index2 = 0;
/* 这种初始化方式会自动补全一位终止符 */
uint8_t target[6] = "#!OTA*";


uint32_t FLASH_ReadWord(uint32_t address)
{
	/* __IO相当于是volatile，防止编译器优化 */
	return *(__IO uint32_t*)address; 
}

void FLASH_Read_half_apge(uint32_t address,uint32_t* arr)
{
	int i = 0;
	for(i = 0 ; i <128 ; i++)
	{
		arr[i] = FLASH_ReadWord(address+i*4);
	}
}


void iap_load_app(uint32_t appxaddr)
{
	    SCB->VTOR = FLASH_MEMORY_BASE | VECT_TAB_OFFSET; /* Vector Table Relocation in Internal SRAM */
			if (((*(__IO uint32_t*)appxaddr) & 0x2FFE0000 ) == 0x20000000)  //判断跳转的地址是否有合法程序存在
			{
					// 向用户的APP程序进行跳转
					JumpAddress = *(__IO uint32_t*) (appxaddr + 4);    // ResetHandle函数的地址
					Jump_To_Application = (func_ptr_t) JumpAddress;    // 将地址强制转换为函数指针            
					__set_MSP(*(__IO uint32_t*) appxaddr);   // 设置用户APP程序的栈地址  
					Jump_To_Application();    // 跳入用户APP程序的ResetHandle处
			}
}


int32_t app_flag_write(uint32_t data ,uint32_t start_add)
{
		FLASH_UnlockAllPages();
		//
		FLASH_ErasePage(start_add);			//写之前先擦一遍，每次擦512Byte
//		if (FLASH_COMPL != FLASH_ProgramWord(start_add, data))		//写
//		{
//				FLASH_LockAllPages();
//				//printf("flash write fail! \r\n");
//				return 1;
//		}
		FLASH_WriteWords(start_add,&data,1);
		FLASH_LockAllPages();
    return 0;
}

int32_t app_flag_write1(uint32_t data ,uint32_t start_add)
{
		FLASH_UnlockAllPages();
	
//		if (FLASH_COMPL != FLASH_ProgramWord(start_add, data))		//写
//		{
//				FLASH_LockAllPages();
//				//printf("flash write fail! \r\n");
//				return 1;
//		}
		FLASH_WriteWords(start_add,&data,1);
		FLASH_LockAllPages();
		
		return 0;
}


/*
64k    :             0 ~10000
boot   :4k           0 ~1000
app    :30k          1000 ~ 8800
reserve:30k          8800 ~ 10000

*/


int32_t app_flash_write(uint32_t *data ,uint32_t Flash_address)
{
    uint32_t i;
	uint32_t start_add;
	start_add = Flash_address;
	
	FLASH_UnlockAllPages();
	//
	for(i = 0;i<FLASH_PAGE_SIZE/FLASH_PAGE_SIZE;i++)
	{
			FLASH_ErasePage(start_add+i*FLASH_PAGE_SIZE);			//写之前先擦一遍，每次擦512Byte
	}
	//
	for(i=0;i<FLASH_PAGE_SIZE/4 ;i++)
	{
//			if (FLASH_COMPL != FLASH_ProgramWord(start_add+i*4, data[i]))		//写
//			{
//					FLASH_LockAllPages();
//					receive_app_done = 0;
//					return 1;
//			}
			FLASH_WriteWords(start_add+i*4, &data[i],1);
	}
	FLASH_LockAllPages();
    return 0;
}





void SYSCTRL_Configuration(void)
{

	 REGBITS_SET(CW_SYSCTRL->AHBEN, (0x5A5A0000 |bv1));
   REGBITS_SET(CW_SYSCTRL->AHBEN, (0x5A5A0000 |bv5));
}


uint32_t data[128] = {0};

int main(void)
{
	int i = 0;
	SYSCTRL_Configuration() ;
	if(FLASH_ReadWord(ir_ota_addr) != 0x87654321)         //第一次烧录
	{
		app_flag_write(0x12345678 ,app_update_flag_addr);//写IAP升级标志
		app_flag_write1(0x66666666,ir_ota_addr);
	}
	while(1)
	{
		if(FLASH_ReadWord(app_update_flag_addr) == 0x12345678)		//上电检测是否需要直接跳转
		{
			receive_app_done = 1;
		}										
		if(receive_app_done)							//已有更新APP
		{	
			receive_app_done = 0;						
			iap_load_app(FLASH_START_ADDR);				//跳转到APP起始地址，期间不能被其他中断打断，否则会跳转失败
		}
		else                                          
		{
				if(FLASH_ReadWord(ir_ota_addr) == 0x87654321)           //需要ota
				{
							//线把备份区的数据拷贝到app
					for( i = 0;i <60;i++)
					{
							 FLASH_Read_half_apge(0x08008800+i*512,data);
							 app_flash_write(data,0x08001000+i*512);
					}
		//				FLASH_Unlock();
		//				for(i=0 ; i<60;i++)
		//				{
		//					FLASH_EraseOnePage(0x08008800+i*512);
		//				}
		//				FLASH_Lock();
					//拷贝完成，清楚标志位
					app_flag_write(0x12345678,app_update_flag_addr);
					app_flag_write1(0x88888888,ir_ota_addr);
				}
		}
	}
}


/**
  * @brief  Configures the different system clocks.
  * @param  None
  * @retval None
  */
void RCC_Configuration(void)
{

    __SYSCTRL_FLASH_CLK_ENABLE();
	
    /* 0. HSI使能并校准 */
    SYSCTRL_HSI_Enable( SYSCTRL_HSIOSC_DIV1);

}



/**
  * @brief  Configure the GPIO Pins.
  * @param  None
  * @retval None
  */
void GPIO_Configuration(void)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};

    GPIO_InitStruct.IT = GPIO_IT_NONE;
    GPIO_InitStruct.Mode = GPIO_MODE_INPUT_PULLUP;    // 输入，外部有上拉电阻
    GPIO_InitStruct.Pins = GPIO_PIN_4;

    __SYSCTRL_GPIOB_CLK_ENABLE();        // 打开GPIOA的配置时钟

    GPIO_Init(CW_GPIOB, &GPIO_InitStruct);
}

void UART1_Configuration(void)
{
    GPIO_InitTypeDef GPIO_InitStructure = {0};
    UART_InitTypeDef UART_InitStructure = {0};

    //时钟使能
    __SYSCTRL_GPIOA_CLK_ENABLE();
	__SYSCTRL_GPIOB_CLK_ENABLE();
    __SYSCTRL_UART1_CLK_ENABLE();

    // 默认UART1.TX 映射到PA08 UART1.RX 映射到PA09，
    // 如需分配其他引脚请自行修改
    // 先设置UART TX RX 复用，后设置GPIO的属性，避免口线上出现毛刺
//    PA05_AFx_UART1RXD();
//    PA06_AFx_UART1TXD();
	
    PA00_AFx_UART1RXD();
	PA01_AFx_UART1TXD();
    GPIO_InitStructure.Pins = GPIO_PIN_1;
    GPIO_InitStructure.Mode = GPIO_MODE_OUTPUT_PP;
    GPIO_Init(CW_GPIOA, &GPIO_InitStructure);

    GPIO_InitStructure.Pins = GPIO_PIN_0;
    GPIO_InitStructure.Mode = GPIO_MODE_INPUT;
    GPIO_Init(CW_GPIOA, &GPIO_InitStructure);

    UART1_DeInit();
    UART_InitStructure.UART_BaudRate = BAUD_RATE;
    UART_InitStructure.UART_Over = UART_Over_16;
    UART_InitStructure.UART_Source = UART_Source_PCLK;
    UART_InitStructure.UART_UclkFreq = PCLK_FREQ;
    UART_InitStructure.UART_StartBit = UART_StartBit_FE;
    UART_InitStructure.UART_StopBits = UART_StopBits_1;
    UART_InitStructure.UART_Parity = UART_Parity_No;
    UART_InitStructure.UART_HardwareFlowControl = UART_HardwareFlowControl_None;
    UART_InitStructure.UART_Mode = UART_Mode_Rx | UART_Mode_Tx;

    UART_Init(CW_UART1, &UART_InitStructure);
}

/******************************************************************************
 * EOF (not truncated)
 ******************************************************************************/
#ifdef  USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
    /* USER CODE BEGIN 6 */
    /* User can add his own implementation to report the file name and line number,
       tex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
    /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */

