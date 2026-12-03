import { provideHttpClient } from '@angular/common/http';
import { HttpTestingController, provideHttpClientTesting } from '@angular/common/http/testing';
import { TestBed } from '@angular/core/testing';

import { OrdersApi } from './orders-api';

describe('OrdersApi', () => {
  let api: OrdersApi;
  let http: HttpTestingController;

  beforeEach(() => {
    TestBed.configureTestingModule({
      providers: [provideHttpClient(), provideHttpClientTesting()],
    });

    api = TestBed.inject(OrdersApi);
    http = TestBed.inject(HttpTestingController);
  });

  afterEach(() => http.verify());

  it('loads the order list from the relative API URL', () => {
    let received: unknown;
    api.list().subscribe((response) => (received = response));

    const request = http.expectOne('/api/orders');
    expect(request.request.method).toBe('GET');
    expect(request.request.headers.get('Accept')).toBe('application/json');

    request.flush({ orders: [] });
    expect(received).toEqual({ orders: [] });
  });

  it('posts the raw marketplace payload as JSON', () => {
    const payload = '{"orders":[{"id":"MP-1001","items":[]}]}';
    api.importOrders(payload).subscribe();

    const request = http.expectOne('/api/import');
    expect(request.request.method).toBe('POST');
    expect(request.request.body).toBe(payload);
    expect(request.request.headers.get('Content-Type')).toContain('application/json');

    request.flush({ created: ['MP-1001'], existing: [], orders: [] });
  });
});
