idf_component_register(SRCS  "main.c" "webserver.c" "storage.c" "network.c" "uart2.c" "nmea_parser.c" "adc.c" "ir_nec.c" "uvk6.c" "uvk6_protocol.c"
                       INCLUDE_DIRS "." PRIV_REQUIRES mdns)
