#pragma once

#define IDR_MANIFEST            1
#define IDI_APP_ICON            2

#define IDC_MODEL_COMBO         1001
#define IDC_BTN_DOWNLOAD_MODEL  1002
#define IDC_EDIT_INPUT_PATH     1003
#define IDC_BTN_BROWSE_INPUT    1004
#define IDC_EDIT_POS_PROMPT     1005
#define IDC_EDIT_NEG_PROMPT     1006
#define IDC_SLIDER_DENOISE      1007
#define IDC_LBL_DENOISE         1008
#define IDC_EDIT_STEPS          1009
#define IDC_EDIT_CFG            1010
#define IDC_EDIT_SEED           1011
#define IDC_BTN_RANDOM_SEED     1012
#define IDC_SLIDER_CONTROLNET   1013
#define IDC_LBL_CONTROLNET      1014
#define IDC_CHK_CONTROLNET      1015
#define IDC_CHK_VAE_TILING      1016
#define IDC_CHK_CLIP_CPU        1017
#define IDC_CHK_OFFLOAD_CPU     1018
#define IDC_BTN_GENERATE        1019
#define IDC_BTN_CANCEL          1020
#define IDC_BTN_SAVE_OUTPUT     1021
#define IDC_BTN_TOGGLE_VIEW     1022
#define IDC_BTN_TOGGLE_LOG      1023
#define IDC_LOG_EDIT            1024
#define IDC_PROGRESS_BAR        1025
#define IDC_STATUS_TEXT         1026
#define IDC_CANVAS_PANEL        1027
#define IDC_COMBO_VRAM_PROFILE  1028
#define IDC_BTN_COPY_LOG        1029
#define IDC_COMBO_UPSCALE       1030
#define IDC_CHK_SMOOTH          1031
#define IDC_BTN_POST_LAST       1032

#define WM_APP_LOG              (WM_APP + 1)
#define WM_APP_PROGRESS         (WM_APP + 2)
#define WM_APP_INFERENCE_DONE   (WM_APP + 3)
#define WM_APP_DOWNLOAD_PROGRESS (WM_APP + 4)
#define WM_APP_DOWNLOAD_DONE    (WM_APP + 5)
