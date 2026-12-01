-- V4 MySQL 数据库：只在 Ubuntu 上执行，开发板本地 SQLite 不变。
CREATE DATABASE IF NOT EXISTS edge_gateway
  CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci;
USE edge_gateway;

-- (设备编号, 记录序号) 是唯一键：同一条采样反复补传只能有一条历史记录。
CREATE TABLE IF NOT EXISTS readings (
    device_id VARCHAR(64) NOT NULL,
    seq BIGINT UNSIGNED NOT NULL,
    sampled_at_utc DATETIME NULL,
    server_received_utc DATETIME NOT NULL,
    temperature DECIMAL(7,1) NOT NULL,
    humidity DECIMAL(5,1) NOT NULL,
    PRIMARY KEY (device_id, seq),
    KEY idx_received (server_received_utc),
    KEY idx_device_time (device_id, sampled_at_utc)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
