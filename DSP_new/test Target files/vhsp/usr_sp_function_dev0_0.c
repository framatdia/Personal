// generated using template: cop_main.template---------------------------------------------
/******************************************************************************************
**
**  Module Name: cop_main.c
**  NOTE: Automatically generated file. DO NOT MODIFY!
**  Description:
**            Main file
**
******************************************************************************************/
// generated using template: arm/custom_include.template-----------------------------------


#ifdef __cplusplus
#include <limits>

extern "C" {
#endif

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include <stdint.h>
#include <complex.h>
#include <time.h>

// x86 libraries:
#include "../include/sp_functions_dev0.h"


#ifdef __cplusplus
}
#endif


// ----------------------------------------------------------------------------------------                // generated using template:generic_macros.template-----------------------------------------
/*********************** Macros (Inline Functions) Definitions ***************************/

// ----------------------------------------------------------------------------------------

#ifndef MAX
#define MAX(value, limit) (((value) > (limit)) ? (value) : (limit))
#endif
#ifndef MIN
#define MIN(value, limit) (((value) < (limit)) ? (value) : (limit))
#endif

// generated using template: VirtualHIL/custom_defines.template----------------------------

typedef unsigned char X_UnInt8;
typedef char X_Int8;
typedef signed short X_Int16;
typedef unsigned short X_UnInt16;
typedef int X_Int32;
typedef unsigned int X_UnInt32;
typedef unsigned int uint;
typedef double real;

// ----------------------------------------------------------------------------------------
// generated using template: custom_consts.template----------------------------------------

// arithmetic constants
#define C_SQRT_2                    1.4142135623730950488016887242097f
#define C_SQRT_3                    1.7320508075688772935274463415059f
#define C_PI                        3.1415926535897932384626433832795f
#define C_E                         2.7182818284590452353602874713527f
#define C_2PI                       6.283185307179586476925286766559f

//@cmp.def.start
//component defines





























//@cmp.def.end


//-----------------------------------------------------------------------------------------
// generated using template: common_variables.template-------------------------------------
// true global variables





// const variables

//@cmp.var.start
// variables
double _can_bus_receive2_cte_switch_constant1__out;
double _can_bus_receive2_p_switch_constant1__out;
double _can_bus_receive2_q_switch_constant1__out;
X_UnInt32 _can_bus_receive2_rcv_cnt_sys_in__out;
double _can_bus_receive2_sys_in__out;
double _can_bus_receive2_v_h_switch_constant1__out;
X_Int32 _can_setup_can1_status_out__out;
X_Int32 _can_setup_can2_status_out__out;
double _ia_ia1__out;
double _ib_ia1__out;
double _ic_ia1__out;
double _scada_input1__out;
double _can_bus_receive2_struct__out;
double _can_bus_receive2_struct__out1;
double _can_bus_receive2_struct__out2;
double _can_bus_receive2_struct__out3;
double _rms_value1__out;
X_UnInt32 _rms_value1__zc;
double _rms_value2__out;
X_UnInt32 _rms_value2__zc;
double _rms_value3__out;
X_UnInt32 _rms_value3__zc;
double _can_bus_receive2_cte_switch_signal_switch1__out;
double _can_bus_receive2_p_switch_signal_switch1__out;
double _can_bus_receive2_q_switch_signal_switch1__out;
double _can_bus_receive2_v_h_switch_signal_switch1__out;
double _can_bus_send2_struct__out[4];
//@cmp.var.end

//@cmp.svar.start
// state variables
double _rms_value1__square_sum;
double _rms_value1__sample_cnt;
double _rms_value1__period_cnt;
double _rms_value1__db_timer;
double _rms_value1__previous_filtered_value;
double _rms_value1__previous_correction;
double _rms_value1__previous_value;
double _rms_value1__correction;
double _rms_value1__filtered_value;
double _rms_value1__out_state;
double _rms_value2__square_sum;
double _rms_value2__sample_cnt;
double _rms_value2__period_cnt;
double _rms_value2__db_timer;
double _rms_value2__previous_filtered_value;
double _rms_value2__previous_correction;
double _rms_value2__previous_value;
double _rms_value2__correction;
double _rms_value2__filtered_value;
double _rms_value2__out_state;
double _rms_value3__square_sum;
double _rms_value3__sample_cnt;
double _rms_value3__period_cnt;
double _rms_value3__db_timer;
double _rms_value3__previous_filtered_value;
double _rms_value3__previous_correction;
double _rms_value3__previous_value;
double _rms_value3__correction;
double _rms_value3__filtered_value;
double _rms_value3__out_state;//@cmp.svar.end

//
// Tunable parameters
//
static struct Tunable_params {
} __attribute__((__packed__)) tunable_params;

void *tunable_params_dev0_cpu0_ptr = &tunable_params;

// Dll function pointers
#if defined(_WIN64)
#else
// Define handles for loading dlls
#endif








// generated using template: virtual_hil/custom_functions.template---------------------------------
void ReInit_user_sp_cpu0_dev0() {
#if DEBUG_MODE
    printf("\n\rReInitTimer");
#endif
    //@cmp.init.block.start
    HIL_OutAO(0x4000, 0.0f);
    HIL_OutAO(0x4001, 0.0f);
    _rms_value1__square_sum = 0x0;
    _rms_value1__sample_cnt = 0x0;
    _rms_value1__period_cnt = 0x0;
    _rms_value1__db_timer = 0x0;
    _rms_value1__previous_filtered_value = 0x0;
    _rms_value1__previous_correction = 0x0;
    _rms_value1__correction = 0x0;
    _rms_value1__previous_value = 0x0;
    _rms_value1__out_state = 0x0;
    _rms_value1__filtered_value = 0x0;
    _rms_value1__db_timer = 0x0;
    _rms_value2__square_sum = 0x0;
    _rms_value2__sample_cnt = 0x0;
    _rms_value2__period_cnt = 0x0;
    _rms_value2__db_timer = 0x0;
    _rms_value2__previous_filtered_value = 0x0;
    _rms_value2__previous_correction = 0x0;
    _rms_value2__correction = 0x0;
    _rms_value2__previous_value = 0x0;
    _rms_value2__out_state = 0x0;
    _rms_value2__filtered_value = 0x0;
    _rms_value2__db_timer = 0x0;
    _rms_value3__square_sum = 0x0;
    _rms_value3__sample_cnt = 0x0;
    _rms_value3__period_cnt = 0x0;
    _rms_value3__db_timer = 0x0;
    _rms_value3__previous_filtered_value = 0x0;
    _rms_value3__previous_correction = 0x0;
    _rms_value3__correction = 0x0;
    _rms_value3__previous_value = 0x0;
    _rms_value3__out_state = 0x0;
    _rms_value3__filtered_value = 0x0;
    _rms_value3__db_timer = 0x0;
    HIL_OutAO(0x4002, 0.0f);
    HIL_OutAO(0x4003, 0.0f);
    HIL_OutAO(0x4004, 0.0f);
    HIL_OutAO(0x4005, 0.0f);
    //@cmp.init.block.end
}


// Dll function pointers and dll reload function
#if defined(_WIN64)
// Define method for reloading dll functions
void ReloadDllFunctions_user_sp_cpu0_dev0(void) {
    // Load each library and setup function pointers
}

void FreeDllFunctions_user_sp_cpu0_dev0(void) {
}

#else
// Define method for reloading dll functions
void ReloadDllFunctions_user_sp_cpu0_dev0(void) {
    // Load each library and setup function pointers
}

void FreeDllFunctions_user_sp_cpu0_dev0(void) {
}
#endif

void load_fmi_libraries_user_sp_cpu0_dev0(void) {
#if defined(_WIN64)
#else
#endif
}


void ReInit_sp_scope_user_sp_cpu0_dev0() {
    // initialise SP Scope buffer pointer
}


// generated using template: virtual_hil/common_timer_counter_handler.template-------------------------

/*****************************************************************************************/
/**
* This function is the handler which performs processing for the timer counter.
* It is called from an interrupt context such that the amount of processing
* performed should be minimized.  It is called when the timer counter expires
* if interrupts are enabled.
*
*
* @param    None
*
* @return   None
*
* @note     None
*
*****************************************************************************************/

void TimerCounterHandler_0_user_sp_cpu0_dev0() {
#if DEBUG_MODE
    printf("\n\rTimerCounterHandler_0");
#endif
    //////////////////////////////////////////////////////////////////////////
    // Set tunable parameters
    //////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////
    // Output block
    //////////////////////////////////////////////////////////////////////////
    //@cmp.out.block.start
    // Generated from the component: CAN Bus Receive2.cte_switch.Constant1
    // Component not supported for this platform. Outputs are zeroed.
    _can_bus_receive2_cte_switch_constant1__out = 0;
    // Generated from the component: CAN Bus Receive2.p_switch.Constant1
    // Component not supported for this platform. Outputs are zeroed.
    _can_bus_receive2_p_switch_constant1__out = 0;
    // Generated from the component: CAN Bus Receive2.q_switch.Constant1
    // Component not supported for this platform. Outputs are zeroed.
    _can_bus_receive2_q_switch_constant1__out = 0;
    // Generated from the component: CAN Bus Receive2.rcv_cnt_sys_in
    // Component not supported for this platform. Outputs are zeroed.
    _can_bus_receive2_rcv_cnt_sys_in__out = 0;
    // Generated from the component: CAN Bus Receive2.sys_in
    // Component not supported for this platform. Outputs are zeroed.
    _can_bus_receive2_sys_in__out = 0;
    // Generated from the component: CAN Bus Receive2.v_h_switch.Constant1
    // Component not supported for this platform. Outputs are zeroed.
    _can_bus_receive2_v_h_switch_constant1__out = 0;
    // Generated from the component: Ia.Ia1
    _ia_ia1__out = (HIL_InFloat(0xc80000 + 0x2));
    // Generated from the component: Ib.Ia1
    _ib_ia1__out = (HIL_InFloat(0xc80000 + 0x3));
    // Generated from the component: Ic.Ia1
    _ic_ia1__out = (HIL_InFloat(0xc80000 + 0x4));
    // Generated from the component: SCADA Input1
    _scada_input1__out = XIo_InFloat(0x2f800000);
    // Generated from the component: Termination1
    // Generated from the component: CAN Bus Receive2.Struct
    // Component not supported for this platform. Outputs are zeroed.
    _can_bus_receive2_struct__out = 0;
    _can_bus_receive2_struct__out1 = 0;
    _can_bus_receive2_struct__out2 = 0;
    _can_bus_receive2_struct__out3 = 0;
    // Generated from the component: CAN1Status
    HIL_OutAO(0x4000, (float)_can_setup_can1_status_out__out);
    // Generated from the component: CAN2Status
    HIL_OutAO(0x4001, (float)_can_setup_can2_status_out__out);
    // Generated from the component: RMS value1
    _rms_value1__previous_filtered_value = _rms_value1__filtered_value;
    if (1)
        _rms_value1__filtered_value = _rms_value1__previous_filtered_value * 0.3716814692820414 + _ia_ia1__out * 0.6283185307179586;
    else
        _rms_value1__filtered_value = _rms_value1__previous_filtered_value * 0.1 + _ia_ia1__out * 0.9;
    _rms_value1__db_timer += 0.0001;
    if( (_rms_value1__filtered_value >= 0.0) && (_rms_value1__previous_filtered_value < 0.0) && (_rms_value1__db_timer >= 0.0) ) {
        _rms_value1__zc = 1;
        _rms_value1__db_timer = 0;
    } else
        _rms_value1__zc = 0;
    _rms_value1__out = _rms_value1__out_state;
    // Generated from the component: RMS value2
    _rms_value2__previous_filtered_value = _rms_value2__filtered_value;
    if (1)
        _rms_value2__filtered_value = _rms_value2__previous_filtered_value * 0.3716814692820414 + _ib_ia1__out * 0.6283185307179586;
    else
        _rms_value2__filtered_value = _rms_value2__previous_filtered_value * 0.1 + _ib_ia1__out * 0.9;
    _rms_value2__db_timer += 0.0001;
    if( (_rms_value2__filtered_value >= 0.0) && (_rms_value2__previous_filtered_value < 0.0) && (_rms_value2__db_timer >= 0.0) ) {
        _rms_value2__zc = 1;
        _rms_value2__db_timer = 0;
    } else
        _rms_value2__zc = 0;
    _rms_value2__out = _rms_value2__out_state;
    // Generated from the component: RMS value3
    _rms_value3__previous_filtered_value = _rms_value3__filtered_value;
    if (1)
        _rms_value3__filtered_value = _rms_value3__previous_filtered_value * 0.3716814692820414 + _ic_ia1__out * 0.6283185307179586;
    else
        _rms_value3__filtered_value = _rms_value3__previous_filtered_value * 0.1 + _ic_ia1__out * 0.9;
    _rms_value3__db_timer += 0.0001;
    if( (_rms_value3__filtered_value >= 0.0) && (_rms_value3__previous_filtered_value < 0.0) && (_rms_value3__db_timer >= 0.0) ) {
        _rms_value3__zc = 1;
        _rms_value3__db_timer = 0;
    } else
        _rms_value3__zc = 0;
    _rms_value3__out = _rms_value3__out_state;
    // Generated from the component: CAN Bus Receive2.cte_switch.Signal switch1
    // Component not supported for this platform. Outputs are zeroed.
    _can_bus_receive2_cte_switch_signal_switch1__out = 0;
    // Generated from the component: CAN Bus Receive2.p_switch.Signal switch1
    // Component not supported for this platform. Outputs are zeroed.
    _can_bus_receive2_p_switch_signal_switch1__out = 0;
    // Generated from the component: CAN Bus Receive2.q_switch.Signal switch1
    // Component not supported for this platform. Outputs are zeroed.
    _can_bus_receive2_q_switch_signal_switch1__out = 0;
    // Generated from the component: CAN Bus Receive2.v_h_switch.Signal switch1
    // Component not supported for this platform. Outputs are zeroed.
    _can_bus_receive2_v_h_switch_signal_switch1__out = 0;
    // Generated from the component: CAN Bus Send2.Struct
    // Component not supported for this platform. Outputs are zeroed.
    _can_bus_send2_struct__out[0] = 0;
    _can_bus_send2_struct__out[1] = 0;
    _can_bus_send2_struct__out[2] = 0;
    _can_bus_send2_struct__out[3] = 0;
    // Generated from the component: cte
    HIL_OutAO(0x4002, (float)_can_bus_receive2_cte_switch_signal_switch1__out);
    // Generated from the component: p
    HIL_OutAO(0x4003, (float)_can_bus_receive2_p_switch_signal_switch1__out);
    // Generated from the component: q
    HIL_OutAO(0x4004, (float)_can_bus_receive2_q_switch_signal_switch1__out);
    // Generated from the component: v_h
    HIL_OutAO(0x4005, (float)_can_bus_receive2_v_h_switch_signal_switch1__out);
    // Generated from the component: CAN Bus Send2.sys_out
    // Component not supported for this platform. Outputs are zeroed.
//@cmp.out.block.end
    //////////////////////////////////////////////////////////////////////////
    // Update block
    //////////////////////////////////////////////////////////////////////////
    //@cmp.update.block.start
    // Generated from the component: RMS value1
    if( _rms_value1__zc ) {
        if (_ia_ia1__out != _rms_value1__previous_value)
            _rms_value1__correction = - _rms_value1__previous_value / (_ia_ia1__out - _rms_value1__previous_value);
        if (_rms_value1__correction < 0)
            _rms_value1__correction = 0;
        else
            _rms_value1__correction = 0;
        _rms_value1__sample_cnt += _rms_value1__correction - _rms_value1__previous_correction;
        _rms_value1__out_state = sqrt(_rms_value1__square_sum / _rms_value1__sample_cnt);
        _rms_value1__sample_cnt = 0;
        _rms_value1__previous_correction = _rms_value1__correction;
        _rms_value1__square_sum = 0;
    } else if ( _rms_value1__sample_cnt >= 5000 ) {
        _rms_value1__out_state = sqrt(_rms_value1__square_sum / _rms_value1__sample_cnt);
        _rms_value1__sample_cnt = 0;
        _rms_value1__square_sum = 0;
    }
    _rms_value1__previous_value = _ia_ia1__out;
    _rms_value1__square_sum += _ia_ia1__out * _ia_ia1__out;
    _rms_value1__sample_cnt ++;
    // Generated from the component: RMS value2
    if( _rms_value2__zc ) {
        if (_ib_ia1__out != _rms_value2__previous_value)
            _rms_value2__correction = - _rms_value2__previous_value / (_ib_ia1__out - _rms_value2__previous_value);
        if (_rms_value2__correction < 0)
            _rms_value2__correction = 0;
        else
            _rms_value2__correction = 0;
        _rms_value2__sample_cnt += _rms_value2__correction - _rms_value2__previous_correction;
        _rms_value2__out_state = sqrt(_rms_value2__square_sum / _rms_value2__sample_cnt);
        _rms_value2__sample_cnt = 0;
        _rms_value2__previous_correction = _rms_value2__correction;
        _rms_value2__square_sum = 0;
    } else if ( _rms_value2__sample_cnt >= 5000 ) {
        _rms_value2__out_state = sqrt(_rms_value2__square_sum / _rms_value2__sample_cnt);
        _rms_value2__sample_cnt = 0;
        _rms_value2__square_sum = 0;
    }
    _rms_value2__previous_value = _ib_ia1__out;
    _rms_value2__square_sum += _ib_ia1__out * _ib_ia1__out;
    _rms_value2__sample_cnt ++;
    // Generated from the component: RMS value3
    if( _rms_value3__zc ) {
        if (_ic_ia1__out != _rms_value3__previous_value)
            _rms_value3__correction = - _rms_value3__previous_value / (_ic_ia1__out - _rms_value3__previous_value);
        if (_rms_value3__correction < 0)
            _rms_value3__correction = 0;
        else
            _rms_value3__correction = 0;
        _rms_value3__sample_cnt += _rms_value3__correction - _rms_value3__previous_correction;
        _rms_value3__out_state = sqrt(_rms_value3__square_sum / _rms_value3__sample_cnt);
        _rms_value3__sample_cnt = 0;
        _rms_value3__previous_correction = _rms_value3__correction;
        _rms_value3__square_sum = 0;
    } else if ( _rms_value3__sample_cnt >= 5000 ) {
        _rms_value3__out_state = sqrt(_rms_value3__square_sum / _rms_value3__sample_cnt);
        _rms_value3__sample_cnt = 0;
        _rms_value3__square_sum = 0;
    }
    _rms_value3__previous_value = _ic_ia1__out;
    _rms_value3__square_sum += _ic_ia1__out * _ic_ia1__out;
    _rms_value3__sample_cnt ++;
    //@cmp.update.block.end
}
// ----------------------------------------------------------------------------------------
//-----------------------------------------------------------------------------------------