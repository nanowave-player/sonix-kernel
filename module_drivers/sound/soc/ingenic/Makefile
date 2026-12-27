
obj-$(CONFIG_SND_ASOC_INGENIC_AS_V2) += as-v2/
ifeq ($(CONFIG_HIBY_R1_AUDIO_MODULE),y)
obj-m += soc_aic.o
soc_aic-y := as-v1/asoc-aic.o as-v1/asoc-dma.o as-v1/asoc-i2s.o boards/hiby_r1.o
else
obj-$(CONFIG_SND_ASOC_INGENIC_AS_V1) += as-v1/
endif

obj-y += icodec/
obj-y += ecodec/
obj-y += boards/

