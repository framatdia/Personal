clear
close all
clc

%% R, X to SCR, R/X
R = 0.6772;
L = 1.4e-3;
omega = 100*pi;

X = L*omega;

RX = R/X
Z = sqrt(R^2 + X^2);

Zb = 400^2/2e4;

SCR = Zb/Z

%% SCR, R/X to R, X

SCR = 10;
RX = 1.59;

omega = 100*pi;
Zb = 400^2/2e4;
Z = Zb/SCR;
X = sqrt(Z^2/(1+RX^2));
R = RX*X
L = X/omega
