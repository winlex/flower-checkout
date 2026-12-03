<?php

declare(strict_types=1);

namespace DoctrineMigrations;

use Doctrine\DBAL\Schema\Schema;
use Doctrine\Migrations\AbstractMigration;

/**
 * Creates the orders table.
 *
 * The schema is intentionally expressed as raw PostgreSQL DDL: the task relies
 * on JSONB, TIMESTAMPTZ and a CHECK constraint, which are clearer in SQL than
 * in Doctrine's portable schema builder.
 */
final class Version20261203090000 extends AbstractMigration
{
    public function getDescription(): string
    {
        return 'Create orders table with a unique external_id and NEW/RELEASED status.';
    }

    public function up(Schema $schema): void
    {
        $this->addSql(<<<'SQL'
            CREATE TABLE orders (
                id          BIGSERIAL PRIMARY KEY,
                external_id TEXT NOT NULL,
                status      TEXT NOT NULL DEFAULT 'NEW',
                items       JSONB NOT NULL DEFAULT '[]'::jsonb,
                created_at  TIMESTAMPTZ NOT NULL DEFAULT now(),
                updated_at  TIMESTAMPTZ NOT NULL DEFAULT now(),
                CONSTRAINT uniq_orders_external_id UNIQUE (external_id),
                CONSTRAINT chk_orders_status CHECK (status IN ('NEW', 'RELEASED'))
            )
            SQL);
    }

    public function down(Schema $schema): void
    {
        $this->addSql('DROP TABLE orders');
    }
}
