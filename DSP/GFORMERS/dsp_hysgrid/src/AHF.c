#include "DSP2833x_Device.h"
#include "DSP2833x_Examples.h"
#include "type_structs.h"

#pragma CODE_SECTION (AHF,"ramfuncs")

struct dq AHF_fun(struct PLL_output PLL_dq, double flag)
{
    struct dq ih_dq_ref;
    struct afbt ih_afbt_ref;
    static double Rh = 0.0;
    static double Kr = 3.46;

    static double u_aux_al5 = 0;
    static double u_aux_be5 = 0;
    static double u_aux_al7 = 0;
    static double u_aux_be7 = 0;
    static double u_aux_1_al5 = 0;
    static double u_aux_1_be5 = 0;
    static double u_aux_1_al7 = 0;
    static double u_aux_1_be7 = 0;
    static double y_aux_al5 = 0;
    static double y_aux_be5 = 0;
    static double y_aux_al7 = 0;
    static double y_aux_be7 = 0;
    static double y_aux_1_al5 = 0;
    static double y_aux_1_be5 = 0;
    static double y_aux_2_al5 = 0;
    static double y_aux_2_be5 = 0;
    static double y_aux_1_al7 = 0;
    static double y_aux_1_be7 = 0;
    static double y_aux_2_al7 = 0;
    static double y_aux_2_be7 = 0;

    static double u_aux_al2 = 0;
    static double u_aux_be2 = 0;
    static double u_aux_al4 = 0;
    static double u_aux_be4 = 0;
    static double u_aux_1_al2 = 0;
    static double u_aux_1_be2 = 0;
    static double u_aux_1_al4 = 0;
    static double u_aux_1_be4 = 0;
    static double y_aux_al2 = 0;
    static double y_aux_be2 = 0;
    static double y_aux_al4 = 0;
    static double y_aux_be4 = 0;
    static double y_aux_1_al2 = 0;
    static double y_aux_1_be2 = 0;
    static double y_aux_2_al2 = 0;
    static double y_aux_2_be2 = 0;
    static double y_aux_1_al4 = 0;
    static double y_aux_1_be4 = 0;
    static double y_aux_2_al4 = 0;
    static double y_aux_2_be4 = 0;

    double cwt_2[4] = {1.999013120731463, 1.996053456856543, 1.993834667466256, 1.987921910910359};
    double Ts_cwt[4] = {0.00004997532801828658, 0.00004990133642141358, 0.0000498458666866564, 0.00004969804777275899};

    if (flag == 0){
        y_aux_al2 = 0.0; y_aux_be2 = 0.0;
        y_aux_al4 = 0.0; y_aux_be4 = 0.0;
        y_aux_al5 = 0.0; y_aux_be5 = 0.0;
        y_aux_al7 = 0.0; y_aux_be7 = 0.0; }
          else{
              u_aux_al2 = (- 2.0*Rh*PLL_dq.alfa_I - PLL_dq.alfa_V);
              u_aux_be2 = (- 2.0*Rh*PLL_dq.beta_I - PLL_dq.beta_V);
              u_aux_al4 = (- 1.0*Rh*PLL_dq.alfa_I - PLL_dq.alfa_V);
              u_aux_be4 = (- 1.0*Rh*PLL_dq.beta_I - PLL_dq.beta_V);
              u_aux_al5 = (- 6.0*Rh*PLL_dq.alfa_I - PLL_dq.alfa_V);
              u_aux_be5 = (- 6.0*Rh*PLL_dq.beta_I - PLL_dq.beta_V);
              u_aux_al7 = (- 5.0*Rh*PLL_dq.alfa_I - PLL_dq.alfa_V);
              u_aux_be7 = (- 5.0*Rh*PLL_dq.beta_I - PLL_dq.beta_V);

              y_aux_al2 = u_aux_al2*Ts - u_aux_1_al2*Ts_cwt[0] + y_aux_1_al2*cwt_2[0] - y_aux_2_al2;
              y_aux_be2 = u_aux_be2*Ts - u_aux_1_be2*Ts_cwt[0] + y_aux_1_be2*cwt_2[0] - y_aux_2_be2;
              y_aux_al4 = u_aux_al4*Ts - u_aux_1_al4*Ts_cwt[1] + y_aux_1_al4*cwt_2[1] - y_aux_2_al4;
              y_aux_be4 = u_aux_be4*Ts - u_aux_1_be4*Ts_cwt[1] + y_aux_1_be4*cwt_2[1] - y_aux_2_be4;
              y_aux_al5 = u_aux_al5*Ts - u_aux_1_al5*Ts_cwt[2] + y_aux_1_al5*cwt_2[2] - y_aux_2_al5;
              y_aux_be5 = u_aux_be5*Ts - u_aux_1_be5*Ts_cwt[2] + y_aux_1_be5*cwt_2[2] - y_aux_2_be5;
              y_aux_al7 = u_aux_al7*Ts - u_aux_1_al7*Ts_cwt[3] + y_aux_1_al7*cwt_2[3] - y_aux_2_al7;
              y_aux_be7 = u_aux_be7*Ts - u_aux_1_be7*Ts_cwt[3] + y_aux_1_be7*cwt_2[3] - y_aux_2_be7;

              ih_afbt_ref.af = Kr*(y_aux_al2 + y_aux_al4 + y_aux_al5 + y_aux_al7);
              ih_afbt_ref.bt = Kr*(y_aux_be2 + y_aux_be4 + y_aux_be5 + y_aux_be7);
              ih_dq_ref.d =  (ih_afbt_ref.af*PLL_dq.cos + ih_afbt_ref.bt*PLL_dq.sin);
              ih_dq_ref.q = (-ih_afbt_ref.af*PLL_dq.sin + ih_afbt_ref.bt*PLL_dq.cos);

              u_aux_1_al5 = u_aux_al5; //Delay uy_aux_al
              u_aux_1_be5 = u_aux_be5; //Delay u_aux_be
              u_aux_1_al7 = u_aux_al7; //Delay u_aux_1_al
              u_aux_1_be7 = u_aux_be7; //Delay u_aux_1_be
              y_aux_2_al5 = y_aux_1_al5; //Delay y_aux_1_al
              y_aux_2_be5 = y_aux_1_be5; //Delay y_aux_1_be
              y_aux_1_al5 = y_aux_al5; //Delay y_aux_al
              y_aux_1_be5 = y_aux_be5; //Delay y_aux_be
              y_aux_2_al7 = y_aux_1_al7; //Delay y_aux_1_al
              y_aux_2_be7 = y_aux_1_be7; //Delay y_aux_1_be
              y_aux_1_al7 = y_aux_al7; //Delay y_aux_al
              y_aux_1_be7 = y_aux_be7; //Delay y_aux_be

              u_aux_1_al2 = u_aux_al2; //Delay uy_aux_al
              u_aux_1_be2 = u_aux_be2; //Delay u_aux_be
              u_aux_1_al4 = u_aux_al4; //Delay u_aux_1_al
              u_aux_1_be4 = u_aux_be4; //Delay u_aux_1_be
              y_aux_2_al2 = y_aux_1_al2; //Delay y_aux_1_al
              y_aux_2_be2 = y_aux_1_be2; //Delay y_aux_1_be
              y_aux_1_al2 = y_aux_al2; //Delay y_aux_al
              y_aux_1_be2 = y_aux_be2; //Delay y_aux_be
              y_aux_2_al4 = y_aux_1_al4; //Delay y_aux_1_al
              y_aux_2_be4 = y_aux_1_be4; //Delay y_aux_1_be
              y_aux_1_al4 = y_aux_al4; //Delay y_aux_al
              y_aux_1_be4 = y_aux_be4; //Delay y_aux_be
          }
    return ih_dq_ref;
}


