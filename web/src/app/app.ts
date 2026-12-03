import { HttpErrorResponse } from '@angular/common/http';
import { Component, OnDestroy, OnInit, computed, inject, signal } from '@angular/core';
import { firstValueFrom } from 'rxjs';

import { OrdersApi } from './orders-api';
import { ImportResponse, Order } from './orders.models';

type BannerKind = 'success' | 'info' | 'error';

interface Banner {
  kind: BannerKind;
  text: string;
}

/** Background refresh interval required by the task. */
const POLL_INTERVAL_MS = 5_000;

@Component({
  selector: 'app-root',
  imports: [],
  templateUrl: './app.html',
  styleUrl: './app.css',
})
export class App implements OnInit, OnDestroy {
  private readonly api = inject(OrdersApi);

  protected readonly orders = signal<Order[]>([]);
  protected readonly loading = signal(false);
  protected readonly importing = signal(false);
  protected readonly banner = signal<Banner | null>(null);
  protected readonly loadError = signal<string | null>(null);
  protected readonly lastUpdated = signal<Date | null>(null);

  protected readonly orderCount = computed(() => this.orders().length);
  protected readonly lastUpdatedLabel = computed(() => {
    const value = this.lastUpdated();
    return value ? `Обновлено в ${this.formatTime(value)}` : 'Ещё не обновлялось';
  });

  private pollTimer: ReturnType<typeof setInterval> | null = null;
  private requestInFlight = false;

  ngOnInit(): void {
    void this.loadOrders();
    this.pollTimer = setInterval(() => void this.loadOrders(true), POLL_INTERVAL_MS);
  }

  ngOnDestroy(): void {
    if (this.pollTimer !== null) {
      clearInterval(this.pollTimer);
    }
  }

  protected refresh(): void {
    void this.loadOrders();
  }

  protected async onFileSelected(event: Event): Promise<void> {
    const input = event.target as HTMLInputElement;
    const file = input.files?.[0];
    input.value = '';

    if (!file) {
      return;
    }

    this.importing.set(true);
    this.banner.set(null);

    try {
      const payload = await file.text();
      const result = await firstValueFrom(this.api.importOrders(payload));
      this.banner.set({
        kind: result.created.length > 0 ? 'success' : 'info',
        text: this.importMessage(result),
      });
      await this.loadOrders(true);
    } catch (error) {
      this.banner.set({
        kind: 'error',
        text: `Ошибка: ${this.describeError(error, `не удалось импортировать «${file.name}».`)}`,
      });
    } finally {
      this.importing.set(false);
    }
  }

  protected statusLabel(status: string): string {
    switch (status) {
      case 'NEW':
        return 'Новый';
      case 'RELEASED':
        return 'Выдан';
      default:
        return status;
    }
  }

  protected statusClass(status: string): string {
    return status === 'RELEASED' ? 'status status--released' : 'status status--new';
  }

  protected formatDate(value: string): string {
    const date = new Date(value);
    if (Number.isNaN(date.getTime())) {
      return value;
    }

    return new Intl.DateTimeFormat('ru-RU', {
      day: '2-digit',
      month: '2-digit',
      year: 'numeric',
      hour: '2-digit',
      minute: '2-digit',
      second: '2-digit',
    }).format(date);
  }

  private async loadOrders(silent = false): Promise<void> {
    if (this.requestInFlight) {
      return;
    }

    this.requestInFlight = true;
    if (!silent) {
      this.loading.set(true);
    }

    try {
      const response = await firstValueFrom(this.api.list());
      this.orders.set(response.orders ?? []);
      this.lastUpdated.set(new Date());
      this.loadError.set(null);
    } catch (error) {
      this.loadError.set(this.describeError(error, 'не удалось загрузить список заказов.'));
    } finally {
      this.requestInFlight = false;
      this.loading.set(false);
    }
  }

  private importMessage(result: ImportResponse): string {
    const statuses = new Map(
      (result.orders ?? []).map((order) => [order.externalId, this.statusLabel(order.status)]),
    );

    const parts: string[] = [];

    if (result.created.length > 0) {
      parts.push(`Заказ создан: ${result.created.join(', ')}.`);
    }

    if (result.existing.length > 0) {
      const details = result.existing.map((externalId) => {
        const status = statuses.get(externalId);
        return status ? `${externalId} (статус: ${status})` : externalId;
      });
      parts.push(`Заказ уже был импортирован: ${details.join(', ')}.`);
    }

    return parts.join(' ');
  }

  private describeError(error: unknown, fallback: string): string {
    if (error instanceof HttpErrorResponse) {
      const body: unknown = error.error;

      if (body !== null && typeof body === 'object' && 'error' in body) {
        const message = (body as { error?: unknown }).error;
        if (typeof message === 'string' && message.trim() !== '') {
          return `${fallback} ${message}`;
        }
      }

      if (typeof body === 'string' && body.trim() !== '') {
        return `${fallback} ${body.trim()}`;
      }

      if (error.status === 0) {
        return `${fallback} Сервер недоступен.`;
      }

      return `${fallback} HTTP ${error.status}.`;
    }

    return `${fallback} Неизвестная ошибка.`;
  }

  private formatTime(date: Date): string {
    return new Intl.DateTimeFormat('ru-RU', {
      hour: '2-digit',
      minute: '2-digit',
      second: '2-digit',
    }).format(date);
  }
}
