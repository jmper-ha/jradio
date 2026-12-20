#include "ethernet.h"

#include <stdio.h>

#include "board.h"
#include "board_config.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_eth.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "wifi_provisioning.h"

static const char *TAG = "eth";

/* 20 MHz is what jumper wires to a module carry without errors; the chip
 * itself would take more. */
#define ETH_W5500_SPI_HZ (20 * 1000 * 1000)
/* Without the interrupt line the driver reads the chip's receive status this
 * often instead. */
#define ETH_W5500_POLL_MS 10U

static esp_eth_handle_t s_eth;
static esp_netif_t *s_netif;

static void ethernet_on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    /* The cable is the network once it has an address, not merely a link:
     * Wi-Fi goes off then, and comes back the moment the link drops rather
     * than when DHCP's lease runs out minutes later. */
    if (base == ETH_EVENT && id == ETHERNET_EVENT_CONNECTED) {
        ESP_LOGI(TAG, "link up");
    } else if (base == ETH_EVENT && id == ETHERNET_EVENT_DISCONNECTED) {
        ESP_LOGI(TAG, "link down");
        wifi_provisioning_set_wired(NULL);
    } else if (base == IP_EVENT && id == IP_EVENT_ETH_GOT_IP) {
        const ip_event_got_ip_t *got = data;
        ESP_LOGI(TAG, "ip " IPSTR " gw " IPSTR, IP2STR(&got->ip_info.ip), IP2STR(&got->ip_info.gw));
        char ipv4[16];
        snprintf(ipv4, sizeof(ipv4), IPSTR, IP2STR(&got->ip_info.ip));
        wifi_provisioning_set_wired(ipv4);
    } else if (base == IP_EVENT && id == IP_EVENT_ETH_LOST_IP) {
        ESP_LOGI(TAG, "address lost");
        wifi_provisioning_set_wired(NULL);
    }
}

esp_err_t ethernet_start(void)
{
    const board_config_t *board = board_config_get();
    if (!board_has_ethernet()) return ESP_ERR_NOT_SUPPORTED;
    // The card's bus: the W5500 sits on it with a CS of its own.
    ESP_RETURN_ON_ERROR(board_spi3_bus_init(), TAG, "SPI3");

    spi_device_interface_config_t device = {
        .mode = 0,
        .clock_speed_hz = ETH_W5500_SPI_HZ,
        .queue_size = 20,
        .spics_io_num = board->eth_cs,
    };
    eth_w5500_config_t w5500 = ETH_W5500_DEFAULT_CONFIG(SPI3_HOST, &device);
    w5500.int_gpio_num = board->eth_int;
    w5500.poll_period_ms = board->eth_int < 0 ? ETH_W5500_POLL_MS : 0U;
    if (board->eth_int >= 0) {
        const esp_err_t isr = gpio_install_isr_service(0);
        if (isr != ESP_OK && isr != ESP_ERR_INVALID_STATE) return isr;
    }

    eth_mac_config_t mac_config = ETH_MAC_DEFAULT_CONFIG();
    eth_phy_config_t phy_config = ETH_PHY_DEFAULT_CONFIG();
    // Tied to the module's reset (BOARD_PIN_RESET) is no GPIO to drive.
    phy_config.reset_gpio_num = board->eth_rst >= 0 ? board->eth_rst : -1;
    esp_eth_mac_t *mac = esp_eth_mac_new_w5500(&w5500, &mac_config);
    esp_eth_phy_t *phy = esp_eth_phy_new_w5500(&phy_config);
    const esp_eth_config_t config = ETH_DEFAULT_CONFIG(mac, phy);
    const esp_err_t installed = mac != NULL && phy != NULL
                                    ? esp_eth_driver_install(&config, &s_eth)
                                    : ESP_ERR_NO_MEM;
    if (installed != ESP_OK) {
        /* The MAC's receive task outlives a failed install, and with a silent
         * chip the INT line reads low, so it fed "frames" into the freed
         * driver and jumped to address 0 a dozen seconds after boot. The bus
         * stays up: the card is on it too. */
        if (mac != NULL) mac->del(mac);
        if (phy != NULL) phy->del(phy);
        ESP_LOGE(TAG, "install: %s", esp_err_to_name(installed));
        return installed;
    }

    // The W5500 has no address of its own; the S3 keeps one for Ethernet.
    uint8_t address[6];
    ESP_RETURN_ON_ERROR(esp_read_mac(address, ESP_MAC_ETH), TAG, "MAC");
    ESP_RETURN_ON_ERROR(esp_eth_ioctl(s_eth, ETH_CMD_S_MAC_ADDR, address), TAG, "set MAC");

    const esp_netif_config_t netif_config = ESP_NETIF_DEFAULT_ETH();
    s_netif = esp_netif_new(&netif_config);
    ESP_RETURN_ON_FALSE(s_netif != NULL, ESP_ERR_NO_MEM, TAG, "netif");
    ESP_RETURN_ON_ERROR(esp_netif_attach(s_netif, esp_eth_new_netif_glue(s_eth)), TAG, "attach");
    ESP_RETURN_ON_ERROR(
        esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID, ethernet_on_event, NULL), TAG,
        "events");
    ESP_RETURN_ON_ERROR(
        esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, ethernet_on_event, NULL), TAG,
        "events");
    ESP_RETURN_ON_ERROR(
        esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_LOST_IP, ethernet_on_event, NULL), TAG,
        "events");
    ESP_RETURN_ON_ERROR(esp_eth_start(s_eth), TAG, "start");
    ESP_LOGI(TAG, "W5500 on SPI3: CS %d INT %d RST %d%s", board->eth_cs, board->eth_int,
             board->eth_rst, board->eth_rst == BOARD_PIN_RESET ? " (the module's)" : "");
    return ESP_OK;
}

