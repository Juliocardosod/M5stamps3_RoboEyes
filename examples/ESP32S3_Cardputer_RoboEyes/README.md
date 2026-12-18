# RoboEyes para M5Cardputer e M5StampS3

Firmware PlatformIO que desenha os olhos da biblioteca RoboEyes no LCD ST7789
do M5Cardputer original (240 × 135), usando um M5StampS3 como controlador.
Além das animações, o exemplo usa Wi-Fi e BLE para observar atividade próxima,
obtém hora por NTP e consulta o clima pelo serviço Open-Meteo.

Este projeto é um exemplo independente dentro do fork
[Juliocardosod/RoboEyes](https://github.com/Juliocardosod/RoboEyes). Ele usa a
biblioteca RoboEyes `v1.1.2` como dependência; o firmware e sua integração com o
Cardputer estão em `src/main.cpp`.

## O que o firmware faz

- Alterna entre expressões calmas, curiosas, felizes, irônicas, convencidas,
  irritadas, entediadas e sonolentas.
- Usa hora local, clima, redes Wi-Fi detectadas e dispositivos BLE próximos
  para influenciar a escolha da expressão. As expressões continuam mudando
  mesmo sem internet.
- Mostra hora, temperatura, previsão de chuva, contagens de Wi-Fi/BLE e humor
  na faixa inferior do display.
- Pisca o LED RGB integrado ao StampS3 ao conectar ao Wi-Fi e depois o ilumina
  suavemente de acordo com o humor.

Hora e clima dependem de uma conexão à internet. A localização padrão é São
Paulo, Brasil; as coordenadas e o fuso podem ser alterados em `src/secrets.h`.
O firmware não requer botões nem sensores adicionais. Wi-Fi e BLE são usados
para varredura, sem conexão a dispositivos próximos.

## Hardware e pinagem

Configuração de referência: M5Cardputer original v1.0 com M5StampS3 ligado ao
display integrado pelo cabo FPC/FLaT.

| Sinal | GPIO |
| --- | ---: |
| SCLK | 36 |
| MOSI | 35 |
| CS | 37 |
| DC | 34 |
| RST | 33 |
| Backlight | 38 |
| LED RGB do StampS3 | 21 |

Se o adaptador ou a revisão do hardware tiver outra ligação, ajuste as
constantes de pinagem no início de `src/main.cpp`.

## Configuração e compilação

1. Instale o [Visual Studio Code](https://code.visualstudio.com/) com a extensão
   PlatformIO, ou instale o [PlatformIO Core](https://platformio.org/install/cli).
2. Copie `src/secrets.h.example` para `src/secrets.h`.
3. Informe SSID e senha no array `WIFI_NETWORKS`. Para várias redes, adicione
   entradas no formato `{"nome da rede", "senha"}`. Se não configurar uma
   rede, as animações e as varreduras de rádio continuam disponíveis offline.
4. Abra esta pasta no PlatformIO e compile, envie para a placa e abra o monitor
   serial a 115200 baud:

   ```sh
   pio run
   pio run --target upload
   pio device monitor
   ```

O ambiente PlatformIO é `stamp-s3-cardputer-display`, definido em
`platformio.ini`. As bibliotecas necessárias são instaladas pelas dependências
declaradas nesse arquivo. O upload pode exigir selecionar a porta serial
correta no PlatformIO.

`src/secrets.h` é ignorado pelo Git para evitar publicar credenciais. Use o
arquivo de exemplo como modelo e não adicione sua cópia preenchida ao fork.

## Personalização

- Altere `LATITUDE`, `LONGITUDE` e `UTC_OFFSET_SECONDS` em `src/secrets.h` para
  ajustar clima e hora local. Open-Meteo não exige chave de API.
- Ajuste a frequência ou a lógica das expressões em `src/main.cpp`.
- O clima é consultado a cada 15 minutos após uma resposta válida; em caso de
  erro, o firmware tenta novamente após um minuto.

O sketch consulta Open-Meteo por HTTPS usando `setInsecure()`, sem validar o
certificado do servidor. Use isso apenas sabendo dessa limitação de segurança.
