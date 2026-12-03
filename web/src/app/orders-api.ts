import { HttpClient, HttpHeaders } from '@angular/common/http';
import { Injectable, inject } from '@angular/core';
import { Observable } from 'rxjs';

import { ImportResponse, OrdersResponse } from './orders.models';

/**
 * Thin HTTP client for the checkout API.
 *
 * Requests are relative to the current origin: in Docker `web` serves the
 * Angular build and proxies `/api`, in dev `ng serve` uses proxy.conf.json.
 */
@Injectable({ providedIn: 'root' })
export class OrdersApi {
  private readonly http = inject(HttpClient);

  private readonly jsonHeaders = new HttpHeaders({
    Accept: 'application/json',
    'Content-Type': 'application/json',
  });

  list(): Observable<OrdersResponse> {
    return this.http.get<OrdersResponse>('/api/orders', {
      headers: { Accept: 'application/json' },
    });
  }

  /**
   * The marketplace payload is sent as-is: the server owns validation and
   * normalisation of the JSON contract.
   */
  importOrders(payload: string): Observable<ImportResponse> {
    return this.http.post<ImportResponse>('/api/import', payload, {
      headers: this.jsonHeaders,
    });
  }
}
